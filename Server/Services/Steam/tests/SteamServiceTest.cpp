#include <gtest/gtest.h>

#include "InMemorySteamRepository.h"
#include "SteamCallGuard.h"
#include "SteamServiceImpl.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

namespace
{
constexpr uint64_t kSteamId = 76561198000006001ULL;
constexpr const char* kInternalToken = "test-internal-token";
constexpr const char* kSessionToken = "steam-session-ticket-abcdefghijklmnop";

// 可配置的 Steam 网关替身：默认可用且校验通过，用于验证落库与白名单；
// available=false 对应仓库未接 Steamworks SDK 的真实现状。
class FakeSteamGateway final : public ISteamGateway
{
public:
    bool available = true;
    SteamSessionValidation validation = SteamSessionValidation::kValid;
    bool achievement_ok = true;
    bool leaderboard_ok = true;
    bool cloud_ok = true;

    bool Available() const override { return available; }

    SteamSessionValidation ValidateSession(uint64_t steam_id, const std::string& session_token,
                                           std::string* error) override
    {
        (void)steam_id;
        (void)session_token;
        if (!available)
        {
            if (error != nullptr)
            {
                *error = "fake gateway unavailable";
            }
            return SteamSessionValidation::kUnavailable;
        }
        return validation;
    }

    bool UnlockAchievement(uint64_t steam_id, const std::string& achievement_id,
                           std::string* error) override
    {
        (void)steam_id;
        (void)achievement_id;
        if (!available || !achievement_ok)
        {
            if (error != nullptr)
            {
                *error = "fake achievement failure";
            }
            return false;
        }
        return true;
    }

    bool UpdateLeaderboard(uint64_t steam_id, const std::string& leaderboard_name, int32_t score,
                           std::string* error) override
    {
        (void)steam_id;
        (void)leaderboard_name;
        (void)score;
        if (!available || !leaderboard_ok)
        {
            if (error != nullptr)
            {
                *error = "fake leaderboard failure";
            }
            return false;
        }
        return true;
    }

    bool SyncCloudSave(uint64_t steam_id, const std::string& save_data,
                       std::string* error) override
    {
        (void)steam_id;
        (void)save_data;
        if (!available || !cloud_ok)
        {
            if (error != nullptr)
            {
                *error = "fake cloud save failure";
            }
            return false;
        }
        return true;
    }
};

class SteamServiceTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        Start(kInternalToken);
    }

    void Start(const std::string& internal_token)
    {
        if (server_)
        {
            server_->Shutdown();
            server_.reset();
        }

        repository_ = std::make_shared<InMemorySteamRepository>();
        gateway_ = std::make_shared<FakeSteamGateway>();
        service_ = std::make_unique<SteamServiceImpl>(repository_, gateway_, internal_token);

        grpc::ServerBuilder builder;
        builder.RegisterService(service_.get());
        int port = 0;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        server_ = builder.BuildAndStart();
        ASSERT_NE(server_, nullptr);
        ASSERT_NE(port, 0);

        channel_ = grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                       grpc::InsecureChannelCredentials());
        stub_ = ::SteamService::SteamService::NewStub(channel_);
    }

    void TearDown() override
    {
        if (server_)
        {
            server_->Shutdown();
            server_.reset();
        }
    }

    static void AsInternal(grpc::ClientContext& context,
                           const std::string& caller = "TowerClimbService",
                           const std::string& token = kInternalToken)
    {
        context.AddMetadata(SteamCallGuard::kCallerMetadata, caller);
        context.AddMetadata(SteamCallGuard::kTokenMetadata, token);
    }

    grpc::Status Validate(uint64_t steam_id, const std::string& token,
                          ::SteamService::ValidateSessionResponse* response)
    {
        ::SteamService::ValidateSessionRequest request;
        request.set_steam_id(steam_id);
        request.set_session_token(token);
        grpc::ClientContext context;
        return stub_->ValidateSession(&context, request, response);
    }

    grpc::Status Unlock(uint64_t steam_id, const std::string& achievement_id,
                        ::SteamService::UnlockAchievementResponse* response, bool internal = true,
                        const std::string& caller = "TowerClimbService",
                        const std::string& token = kInternalToken)
    {
        ::SteamService::UnlockAchievementRequest request;
        request.set_steam_id(steam_id);
        request.set_achievement_id(achievement_id);
        grpc::ClientContext context;
        if (internal)
        {
            AsInternal(context, caller, token);
        }
        return stub_->UnlockAchievement(&context, request, response);
    }

    grpc::Status UpdateBoard(uint64_t steam_id, const std::string& name, int32_t score,
                             ::SteamService::UpdateLeaderboardResponse* response,
                             bool internal = true, const std::string& caller = "SeasonService")
    {
        ::SteamService::UpdateLeaderboardRequest request;
        request.set_steam_id(steam_id);
        request.set_leaderboard_name(name);
        request.set_score(score);
        grpc::ClientContext context;
        if (internal)
        {
            AsInternal(context, caller);
        }
        return stub_->UpdateLeaderboard(&context, request, response);
    }

    grpc::Status SyncSave(uint64_t steam_id, const std::string& save_data,
                          ::SteamService::SyncCloudSaveResponse* response)
    {
        ::SteamService::SyncCloudSaveRequest request;
        request.set_steam_id(steam_id);
        request.set_save_data(save_data);
        grpc::ClientContext context;
        return stub_->SyncCloudSave(&context, request, response);
    }

    std::shared_ptr<InMemorySteamRepository> repository_;
    std::shared_ptr<FakeSteamGateway> gateway_;
    std::unique_ptr<SteamServiceImpl> service_;
    std::unique_ptr<grpc::Server> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<::SteamService::SteamService::Stub> stub_;
};
}

TEST_F(SteamServiceTest, UnconfiguredGatewayReturnsUnavailableForAllRpcs)
{
    gateway_->available = false;

    ::SteamService::ValidateSessionResponse session;
    ASSERT_TRUE(Validate(kSteamId, kSessionToken, &session).ok());
    EXPECT_EQ(session.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(session.valid());
    EXPECT_EQ(repository_->SessionCount(), 0U);

    ::SteamService::UnlockAchievementResponse achievement;
    ASSERT_TRUE(Unlock(kSteamId, "FLOOR_10", &achievement).ok());
    EXPECT_EQ(achievement.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(repository_->FindAchievement(kSteamId, "FLOOR_10").has_value());

    ::SteamService::UpdateLeaderboardResponse leaderboard;
    ASSERT_TRUE(UpdateBoard(kSteamId, "season_1", 100, &leaderboard).ok());
    EXPECT_EQ(leaderboard.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(repository_->FindLeaderboard(kSteamId, "season_1").has_value());

    ::SteamService::SyncCloudSaveResponse save;
    ASSERT_TRUE(SyncSave(kSteamId, "{\"volume\":0.5}", &save).ok());
    EXPECT_EQ(save.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(repository_->FindCloudSave(kSteamId).has_value());
}

TEST_F(SteamServiceTest, InvalidSessionDoesNotFakeValid)
{
    gateway_->validation = SteamSessionValidation::kInvalid;

    ::SteamService::ValidateSessionResponse response;
    ASSERT_TRUE(Validate(kSteamId, kSessionToken, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::UNAUTHORIZED);
    EXPECT_FALSE(response.valid());
    EXPECT_EQ(repository_->SessionCount(), 0U);
}

TEST_F(SteamServiceTest, ValidSessionIsPersistedAndServedFromLocalTable)
{
    ::SteamService::ValidateSessionResponse first;
    ASSERT_TRUE(Validate(kSteamId, kSessionToken, &first).ok());
    EXPECT_EQ(first.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(first.valid());
    EXPECT_EQ(repository_->SessionCount(), 1U);

    // 网关随后不可用，但本地会话仍可校验通过
    gateway_->available = false;
    ::SteamService::ValidateSessionResponse second;
    ASSERT_TRUE(Validate(kSteamId, kSessionToken, &second).ok());
    EXPECT_EQ(second.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(second.valid());

    // 未落库的另一个 token 不会被本地表放行
    ::SteamService::ValidateSessionResponse unknown;
    ASSERT_TRUE(Validate(kSteamId, "another-ticket-not-persisted", &unknown).ok());
    EXPECT_EQ(unknown.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(unknown.valid());
}

TEST_F(SteamServiceTest, AchievementsRejectClientDirectAndNonWhitelistedCallers)
{
    ::SteamService::UnlockAchievementResponse response;

    const grpc::Status direct = Unlock(kSteamId, "FLOOR_10", &response, false);
    EXPECT_EQ(direct.error_code(), grpc::StatusCode::PERMISSION_DENIED);
    EXPECT_EQ(direct.error_message(), SteamCallGuard::kRejectedReason);

    const grpc::Status outsider =
        Unlock(kSteamId, "FLOOR_10", &response, true, "SomeOtherService");
    EXPECT_EQ(outsider.error_code(), grpc::StatusCode::PERMISSION_DENIED);

    const grpc::Status wrong_token =
        Unlock(kSteamId, "FLOOR_10", &response, true, "TowerClimbService", "wrong-token");
    EXPECT_EQ(wrong_token.error_code(), grpc::StatusCode::PERMISSION_DENIED);

    EXPECT_FALSE(repository_->FindAchievement(kSteamId, "FLOOR_10").has_value());

    ASSERT_TRUE(Unlock(kSteamId, "FLOOR_10", &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(repository_->FindAchievement(kSteamId, "FLOOR_10").has_value());
}

TEST_F(SteamServiceTest, LeaderboardUpdatesRequireInternalCallerAndPersistScore)
{
    ::SteamService::UpdateLeaderboardResponse response;

    const grpc::Status direct = UpdateBoard(kSteamId, "season_1", 100, &response, false);
    EXPECT_EQ(direct.error_code(), grpc::StatusCode::PERMISSION_DENIED);
    EXPECT_FALSE(repository_->FindLeaderboard(kSteamId, "season_1").has_value());

    ASSERT_TRUE(UpdateBoard(kSteamId, "season_1", 150, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    const auto stored = repository_->FindLeaderboard(kSteamId, "season_1");
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->score, 150);
}

TEST_F(SteamServiceTest, EmptyInternalTokenFailsClosed)
{
    Start("");

    ::SteamService::UnlockAchievementResponse response;
    const grpc::Status status =
        Unlock(kSteamId, "FLOOR_10", &response, true, "TowerClimbService", "");
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
    EXPECT_FALSE(repository_->FindAchievement(kSteamId, "FLOOR_10").has_value());
}

TEST_F(SteamServiceTest, SyncCloudSaveAllowsClientAndPersistsGatewayResult)
{
    ::SteamService::SyncCloudSaveResponse response;
    ASSERT_TRUE(SyncSave(kSteamId, "{\"fov\":90,\"keybind\":\"WASD\"}", &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);

    const auto stored = repository_->FindCloudSave(kSteamId);
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->save_data, "{\"fov\":90,\"keybind\":\"WASD\"}");
}

TEST_F(SteamServiceTest, GatewayFailuresMapToUnavailableAndDoNotPersist)
{
    gateway_->achievement_ok = false;
    gateway_->leaderboard_ok = false;
    gateway_->cloud_ok = false;

    ::SteamService::UnlockAchievementResponse achievement;
    ASSERT_TRUE(Unlock(kSteamId, "FLOOR_10", &achievement).ok());
    EXPECT_EQ(achievement.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(repository_->FindAchievement(kSteamId, "FLOOR_10").has_value());

    ::SteamService::UpdateLeaderboardResponse leaderboard;
    ASSERT_TRUE(UpdateBoard(kSteamId, "season_1", 100, &leaderboard).ok());
    EXPECT_EQ(leaderboard.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(repository_->FindLeaderboard(kSteamId, "season_1").has_value());

    ::SteamService::SyncCloudSaveResponse save;
    ASSERT_TRUE(SyncSave(kSteamId, "{\"volume\":0.5}", &save).ok());
    EXPECT_EQ(save.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(repository_->FindCloudSave(kSteamId).has_value());
}

TEST_F(SteamServiceTest, OversizedCloudSaveIsRejected)
{
    ::SteamService::SyncCloudSaveResponse response;
    ASSERT_TRUE(SyncSave(kSteamId, std::string(STEAM_MAX_SAVE_DATA_BYTES + 1, 'x'), &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::INVALID_PARAMETER);
    EXPECT_FALSE(repository_->FindCloudSave(kSteamId).has_value());
}
