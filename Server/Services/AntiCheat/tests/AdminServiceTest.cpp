#include <gtest/gtest.h>

#include "AntiCheatAdminServiceImpl.h"
#include "InMemoryAdminRepository.h"
#include "InMemoryReportRepository.h"
#include "ReportTypes.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>
#include <vector>

namespace
{
constexpr uint64_t kReporter = 76561198000007001ULL;
constexpr uint64_t kSuspect = 76561198000007002ULL;
constexpr const char* kAdminToken = "admin-test-token";

using ::AntiCheatService::REPORT_TICKET_STATUS_IN_REVIEW;
using ::AntiCheatService::REPORT_TICKET_STATUS_RESOLVED;

class AdminServiceTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        Start({"127.0.0.1", "::1"});
    }

    void Start(const std::vector<std::string>& ip_whitelist)
    {
        report_repository_ = std::make_shared<InMemoryReportRepository>();
        admin_repository_ = std::make_shared<InMemoryAdminRepository>();

        AdminAuthConfig config;
        config.enabled = true;
        config.token = kAdminToken;
        config.ip_whitelist = ip_whitelist;
        config.cooldown_max_seconds = 3600;
        config.idempotency_ttl_days = 90;
        AdminLimits limits;
        limits.cooldown_max_seconds = config.cooldown_max_seconds;
        limits.idempotency_ttl_days = config.idempotency_ttl_days;

        service_ = std::make_unique<AntiCheatAdminServiceImpl>(
            report_repository_, admin_repository_, AdminAuthGuard(config), limits);

        grpc::ServerBuilder builder;
        builder.RegisterService(service_.get());
        int port = 0;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        server_ = builder.BuildAndStart();
        ASSERT_NE(server_, nullptr);
        ASSERT_NE(port, 0);
        stub_ = ::AntiCheatService::AntiCheatAdminService::NewStub(grpc::CreateChannel(
            "127.0.0.1:" + std::to_string(port), grpc::InsecureChannelCredentials()));
    }

    void TearDown() override
    {
        if (server_)
        {
            server_->Shutdown();
            server_.reset();
        }
    }

    uint64_t CreateTicket()
    {
        SubmitReportInput input;
        input.reporter_id = kReporter;
        input.suspect_id = kSuspect;
        input.violation_type = VIOLATION_IDLE_GRIEF;
        input.reason = "admin test";
        input.idempotency_key = "seed-" + std::to_string(++seed_);
        ReportEvidenceInput evidence;
        evidence.evidence_type = EVIDENCE_DS_EVENT_STREAM;
        evidence.storage_uri = "ds://event-stream/admin";
        input.evidence.push_back(evidence);

        const SubmitReportResult result = report_repository_->SubmitReport(input);
        EXPECT_EQ(result.error_code, 0);
        return result.ticket.report_id;
    }

    ::AntiCheatService::UpdateReportTicketStatusResponse UpdateStatus(
        uint64_t report_id, ::AntiCheatService::ReportTicketStatus new_status,
        ::AntiCheatService::ReportTicketStatus expected_status, const std::string& key,
        const std::string& token = kAdminToken, const std::string& reason = "operator note")
    {
        ::AntiCheatService::UpdateReportTicketStatusRequest request;
        request.set_report_id(report_id);
        request.set_new_status(new_status);
        request.set_expected_status(expected_status);
        request.set_operator_id("ops-1");
        request.set_reason(reason);
        request.set_idempotency_key(key);

        ::AntiCheatService::UpdateReportTicketStatusResponse response;
        grpc::ClientContext context;
        if (!token.empty())
        {
            context.AddMetadata("x-admin-token", token);
        }
        stub_->UpdateReportTicketStatus(&context, request, &response);
        return response;
    }

    ::AntiCheatService::ApplyPunishmentResponse ApplyPunishment(
        uint32_t punishment_type, uint32_t duration_seconds, const std::string& key,
        uint64_t source_report_id = 0)
    {
        ::AntiCheatService::ApplyPunishmentRequest request;
        request.set_target_steam_id(kSuspect);
        request.set_punishment_type(
            static_cast<::AntiCheatService::PunishmentType>(punishment_type));
        request.set_reason("admin punishment");
        request.set_source_report_id(source_report_id);
        request.set_duration_seconds(duration_seconds);
        request.set_operator_id("ops-1");
        request.set_idempotency_key(key);

        ::AntiCheatService::ApplyPunishmentResponse response;
        grpc::ClientContext context;
        context.AddMetadata("x-admin-token", kAdminToken);
        stub_->ApplyPunishment(&context, request, &response);
        return response;
    }

    std::shared_ptr<InMemoryReportRepository> report_repository_;
    std::shared_ptr<InMemoryAdminRepository> admin_repository_;
    std::unique_ptr<AntiCheatAdminServiceImpl> service_;
    std::unique_ptr<grpc::Server> server_;
    std::unique_ptr<::AntiCheatService::AntiCheatAdminService::Stub> stub_;
    uint64_t seed_ = 0;
};

TEST_F(AdminServiceTest, RejectsMissingAdminToken)
{
    const auto response = UpdateStatus(CreateTicket(), REPORT_TICKET_STATUS_IN_REVIEW,
                                       ::AntiCheatService::REPORT_TICKET_STATUS_UNSPECIFIED,
                                       "auth-missing", "");
    EXPECT_EQ(response.error_code(), ErrorCode::INSUFFICIENT_PERMISSIONS);
}

TEST_F(AdminServiceTest, RejectsWrongAdminToken)
{
    const auto response = UpdateStatus(CreateTicket(), REPORT_TICKET_STATUS_IN_REVIEW,
                                       ::AntiCheatService::REPORT_TICKET_STATUS_UNSPECIFIED,
                                       "auth-wrong", "wrong-token");
    EXPECT_EQ(response.error_code(), ErrorCode::ADMIN_AUTH_FAILED);
}

TEST_F(AdminServiceTest, RejectsNonWhitelistedIp)
{
    TearDown();
    Start({"10.0.0.1"});
    const auto response = UpdateStatus(CreateTicket(), REPORT_TICKET_STATUS_IN_REVIEW,
                                       ::AntiCheatService::REPORT_TICKET_STATUS_UNSPECIFIED,
                                       "ip-denied");
    EXPECT_EQ(response.error_code(), ErrorCode::ADMIN_IP_NOT_ALLOWED);
}

TEST_F(AdminServiceTest, CasConflictReturnsStateConflict)
{
    const uint64_t report_id = CreateTicket();
    const auto response = UpdateStatus(report_id, REPORT_TICKET_STATUS_IN_REVIEW,
                                       REPORT_TICKET_STATUS_RESOLVED, "cas-conflict");
    EXPECT_EQ(response.error_code(), ErrorCode::TICKET_STATE_CONFLICT);

    const auto stored = report_repository_->GetReportByNumericId(report_id);
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->status, REPORT_STATUS_PENDING);
}

TEST_F(AdminServiceTest, IllegalTransitionDoesNotWrite)
{
    const uint64_t report_id = CreateTicket();
    const auto response = UpdateStatus(report_id, REPORT_TICKET_STATUS_RESOLVED,
                                       ::AntiCheatService::REPORT_TICKET_STATUS_UNSPECIFIED,
                                       "illegal-transition");
    EXPECT_EQ(response.error_code(), ErrorCode::TICKET_STATE_CONFLICT);

    const auto stored = report_repository_->GetReportByNumericId(report_id);
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->status, REPORT_STATUS_PENDING);
}

TEST_F(AdminServiceTest, IdempotentReplayAndRequestConflict)
{
    const uint64_t report_id = CreateTicket();
    const auto first = UpdateStatus(report_id, REPORT_TICKET_STATUS_IN_REVIEW,
                                    ::AntiCheatService::REPORT_TICKET_STATUS_UNSPECIFIED,
                                    "idem-1");
    ASSERT_EQ(first.error_code(), ErrorCode::SUCCESS);
    EXPECT_FALSE(first.replayed());

    const auto replay = UpdateStatus(report_id, REPORT_TICKET_STATUS_IN_REVIEW,
                                     ::AntiCheatService::REPORT_TICKET_STATUS_UNSPECIFIED,
                                     "idem-1");
    ASSERT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(replay.replayed());

    // 同 key 不同请求体
    const auto conflict = UpdateStatus(report_id, REPORT_TICKET_STATUS_IN_REVIEW,
                                       ::AntiCheatService::REPORT_TICKET_STATUS_UNSPECIFIED,
                                       "idem-1", kAdminToken, "changed reason");
    EXPECT_EQ(conflict.error_code(), ErrorCode::IDEMPOTENCY_CONFLICT);
}

TEST_F(AdminServiceTest, CooldownPunishmentWritesAppealWindowAndBlocksStacking)
{
    const auto response = ApplyPunishment(ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN, 600, "pun-1");
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_NE(response.punishment_id(), 0u);
    EXPECT_GT(response.expires_at(), 0u);
    EXPECT_GE(response.appeal_deadline(), response.expires_at());
    EXPECT_EQ(response.appeal_deadline() - response.expires_at(),
              ADMIN_APPEAL_WINDOW_SECONDS - 600);

    const auto stacked = ApplyPunishment(ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN, 600, "pun-2");
    EXPECT_EQ(stacked.error_code(), ErrorCode::PUNISHMENT_CONFLICT);

    const auto zero_duration =
        ApplyPunishment(ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN, 0, "pun-3");
    EXPECT_EQ(zero_duration.error_code(), ErrorCode::INVALID_PARAMETER);
}

TEST_F(AdminServiceTest, PermanentBanAllowedAndWarningDoesNotConflict)
{
    const auto warning = ApplyPunishment(ADMIN_PUNISHMENT_WARNING, 0, "pun-warning");
    ASSERT_EQ(warning.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(warning.expires_at(), 0u);

    const auto ban = ApplyPunishment(ADMIN_PUNISHMENT_ACCOUNT_BAN, 0, "pun-ban");
    ASSERT_EQ(ban.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(ban.expires_at(), 0u);  // 永久
    EXPECT_GT(ban.appeal_deadline(), 0u);

    const auto ban_again = ApplyPunishment(ADMIN_PUNISHMENT_ACCOUNT_BAN, 3600, "pun-ban-2");
    EXPECT_EQ(ban_again.error_code(), ErrorCode::PUNISHMENT_CONFLICT);
}
}
