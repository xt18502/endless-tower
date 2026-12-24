#include <gtest/gtest.h>

#include "InMemorySeasonRepository.h"
#include "SeasonCatalog.h"
#include "SeasonServiceImpl.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
constexpr uint32_t kSeasonId = 7;
constexpr uint64_t kSteamId = 76561198000005001ULL;
constexpr uint64_t kOtherSteamId = 76561198000005002ULL;

SeasonDefinition MakeSeason(bool active = true)
{
    SeasonDefinition season;
    season.season_id = kSeasonId;
    season.season_name = "Season Test";
    season.start_time = 0;
    season.end_time = 0;
    season.is_active = active;

    SeasonTaskDefinition first;
    first.task_id = 1;
    first.task_name = "Climb 10 floors";
    first.task_type = 1;
    first.target_value = 10;
    season.tasks.push_back(first);

    SeasonTaskDefinition second;
    second.task_id = 2;
    second.task_name = "Climb 30 floors";
    second.task_type = 1;
    second.target_value = 30;
    season.tasks.push_back(second);
    return season;
}

class SeasonServiceTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        Start(std::vector<SeasonDefinition>{MakeSeason()}, kSeasonId);
    }

    void Start(std::vector<SeasonDefinition> seasons, uint32_t current_season_id)
    {
        if (server_)
        {
            server_->Shutdown();
            server_.reset();
        }

        repository_ = std::make_shared<InMemorySeasonRepository>();
        catalog_ = std::make_shared<SeasonCatalog>(std::move(seasons), current_season_id);
        service_ = std::make_unique<SeasonServiceImpl>(repository_, catalog_);

        grpc::ServerBuilder builder;
        builder.RegisterService(service_.get());
        int port = 0;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        server_ = builder.BuildAndStart();
        ASSERT_NE(server_, nullptr);
        ASSERT_NE(port, 0);

        channel_ = grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                       grpc::InsecureChannelCredentials());
        stub_ = ::SeasonService::SeasonService::NewStub(channel_);
    }

    void TearDown() override
    {
        if (server_)
        {
            server_->Shutdown();
            server_.reset();
        }
    }

    ::SeasonService::GetSeasonTasksResponse GetTasks(uint64_t steam_id, uint32_t season_id)
    {
        ::SeasonService::GetSeasonTasksRequest request;
        request.set_steam_id(steam_id);
        request.set_season_id(season_id);
        ::SeasonService::GetSeasonTasksResponse response;
        grpc::ClientContext context;
        stub_->GetSeasonTasks(&context, request, &response);
        return response;
    }

    ::SeasonService::CompleteTaskResponse Complete(uint64_t steam_id, uint32_t task_id)
    {
        ::SeasonService::CompleteTaskRequest request;
        request.set_steam_id(steam_id);
        request.set_task_id(task_id);
        ::SeasonService::CompleteTaskResponse response;
        grpc::ClientContext context;
        stub_->CompleteTask(&context, request, &response);
        return response;
    }

    std::shared_ptr<InMemorySeasonRepository> repository_;
    std::shared_ptr<SeasonCatalog> catalog_;
    std::unique_ptr<SeasonServiceImpl> service_;
    std::unique_ptr<grpc::Server> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<::SeasonService::SeasonService::Stub> stub_;
};
}

TEST_F(SeasonServiceTest, CurrentSeasonServesConfiguredDefinition)
{
    ::SeasonService::GetCurrentSeasonRequest request;
    ::SeasonService::GetCurrentSeasonResponse response;
    grpc::ClientContext context;
    ASSERT_TRUE(stub_->GetCurrentSeason(&context, request, &response).ok());

    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.season_id(), kSeasonId);
    EXPECT_EQ(response.season_name(), "Season Test");
    EXPECT_TRUE(response.is_active());
}

TEST_F(SeasonServiceTest, CurrentSeasonWithoutConfigIsUnavailable)
{
    Start({}, 0);

    ::SeasonService::GetCurrentSeasonRequest request;
    ::SeasonService::GetCurrentSeasonResponse response;
    grpc::ClientContext context;
    ASSERT_TRUE(stub_->GetCurrentSeason(&context, request, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
}

TEST_F(SeasonServiceTest, SeasonTasksMergeConfigWithStoredProgress)
{
    const auto completed = Complete(kSteamId, 1);
    EXPECT_EQ(completed.error_code(), ErrorCode::SUCCESS);

    const auto response = GetTasks(kSteamId, 0);
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(response.tasks_size(), 2);

    EXPECT_EQ(response.tasks(0).task_id(), 1U);
    EXPECT_EQ(response.tasks(0).task_name(), "Climb 10 floors");
    EXPECT_EQ(response.tasks(0).task_type(), 1U);
    EXPECT_EQ(response.tasks(0).target_value(), 10U);
    EXPECT_EQ(response.tasks(0).progress(), 10U);
    EXPECT_TRUE(response.tasks(0).completed());

    EXPECT_EQ(response.tasks(1).task_id(), 2U);
    EXPECT_EQ(response.tasks(1).progress(), 0U);
    EXPECT_FALSE(response.tasks(1).completed());
}

TEST_F(SeasonServiceTest, SeasonTasksRejectInvalidOrUnknownSeason)
{
    EXPECT_EQ(GetTasks(0, 0).error_code(), ErrorCode::INVALID_PARAMETER);
    EXPECT_EQ(GetTasks(kSteamId, 99).error_code(), ErrorCode::RESOURCE_NOT_FOUND);
}

TEST_F(SeasonServiceTest, CompleteTaskIsIdempotentByTaskId)
{
    EXPECT_EQ(Complete(kSteamId, 1).error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(Complete(kSteamId, 1).error_code(), ErrorCode::SUCCESS);

    const auto response = GetTasks(kSteamId, kSeasonId);
    ASSERT_EQ(response.tasks_size(), 2);
    EXPECT_EQ(response.tasks(0).progress(), 10U);
    EXPECT_TRUE(response.tasks(0).completed());
}

TEST_F(SeasonServiceTest, CompleteTaskRejectsUnknownTask)
{
    EXPECT_EQ(Complete(kSteamId, 999).error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    EXPECT_EQ(Complete(0, 1).error_code(), ErrorCode::INVALID_PARAMETER);
}

TEST_F(SeasonServiceTest, CompleteTaskRejectsInactiveSeason)
{
    Start(std::vector<SeasonDefinition>{MakeSeason(false)}, kSeasonId);
    EXPECT_EQ(Complete(kSteamId, 1).error_code(), ErrorCode::INVALID_REQUEST);
}

TEST_F(SeasonServiceTest, LeaderboardIsEmptyWhenNoRows)
{
    ::SeasonService::GetLeaderboardRequest request;
    ::SeasonService::GetLeaderboardResponse response;
    grpc::ClientContext context;
    ASSERT_TRUE(stub_->GetLeaderboard(&context, request, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.entries_size(), 0);
}

TEST_F(SeasonServiceTest, LeaderboardOrdersByFloorThenRankedSeedAndKeepsStoredScore)
{
    repository_->SeedLeaderboardEntry({kSeasonId, kOtherSteamId, "Lower Floor", 10, 1000, 50, 1});
    repository_->SeedLeaderboardEntry({kSeasonId, kSteamId, "Best", 12, 4200, 90, 2});
    repository_->SeedLeaderboardEntry({kSeasonId, 76561198000005003ULL, "Tie Winner", 10, 1000, 20, 3});
    repository_->SeedLeaderboardEntry({99, 76561198000005004ULL, "Other Season", 99, 9900, 1, 4});

    ::SeasonService::GetLeaderboardRequest request;
    ::SeasonService::GetLeaderboardResponse response;
    grpc::ClientContext context;
    ASSERT_TRUE(stub_->GetLeaderboard(&context, request, &response).ok());

    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(response.entries_size(), 3);

    EXPECT_EQ(response.entries(0).steam_id(), kSteamId);
    EXPECT_EQ(response.entries(0).rank(), 1U);
    EXPECT_EQ(response.entries(0).floor_reached(), 12U);
    EXPECT_EQ(response.entries(0).score(), 4200U);  // 原样映射，不用层数推算

    EXPECT_EQ(response.entries(1).player_name(), "Tie Winner");
    EXPECT_EQ(response.entries(1).rank(), 2U);
    EXPECT_EQ(response.entries(1).floor_reached(), 10U);

    EXPECT_EQ(response.entries(2).player_name(), "Lower Floor");
    EXPECT_EQ(response.entries(2).rank(), 3U);
    EXPECT_EQ(response.entries(2).score(), 1000U);
}

TEST(SeasonCatalogTest, LoadsConfigFile)
{
    const std::string path = "/tmp/endless_tower_season_test_config.json";
    {
        std::ofstream stream(path);
        ASSERT_TRUE(stream.is_open());
        stream << R"({
  "current_season_id": 3,
  "seasons": [
    {
      "season_id": 3,
      "season_name": "Configured Season",
      "start_time": 0,
      "end_time": 0,
      "is_active": true,
      "tasks": [
        {"task_id": 11, "task_name": "Task A", "task_type": 2, "target_value": 5}
      ]
    }
  ]
})";
    }

    const SeasonCatalog catalog = SeasonCatalog::LoadFromFile(path);
    ASSERT_TRUE(catalog.HasConfig());
    EXPECT_FALSE(catalog.IsPlaceholder());
    ASSERT_EQ(catalog.Current()->season_id, 3U);
    EXPECT_EQ(catalog.Current()->season_name, "Configured Season");
    ASSERT_EQ(catalog.Current()->tasks.size(), 1U);
    EXPECT_EQ(catalog.Current()->tasks[0].task_id, 11U);
    EXPECT_EQ(catalog.Current()->tasks[0].target_value, 5U);
    std::remove(path.c_str());
}

TEST(SeasonCatalogTest, PlaceholderConfigIsFlagged)
{
    const std::string path = "/tmp/endless_tower_season_placeholder_config.json";
    {
        std::ofstream stream(path);
        ASSERT_TRUE(stream.is_open());
        stream << R"({
  "placeholder": true,
  "current_season_id": 1,
  "seasons": [
    {
      "season_id": 1,
      "season_name": "Season 1",
      "start_time": 0,
      "end_time": 0,
      "is_active": true,
      "tasks": [
        {"task_id": 1, "task_name": "Placeholder", "task_type": 1, "target_value": 10}
      ]
    }
  ]
})";
    }

    const SeasonCatalog catalog = SeasonCatalog::LoadFromFile(path);
    ASSERT_TRUE(catalog.HasConfig());
    EXPECT_TRUE(catalog.IsPlaceholder());
    std::remove(path.c_str());
}

TEST(SeasonCatalogTest, MissingFileServesNoSeason)
{
    const SeasonCatalog catalog =
        SeasonCatalog::LoadFromFile("/tmp/endless_tower_missing_season_config.json");
    EXPECT_FALSE(catalog.HasConfig());
    EXPECT_TRUE(catalog.Seasons().empty());
}
