#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>

class SeasonServiceImpl final : public ::SeasonService::Service
{
public:
    SeasonServiceImpl();
    ~SeasonServiceImpl() override;

    grpc::Status GetCurrentSeason(
        grpc::ServerContext* context,
        const ::GetCurrentSeasonRequest* request,
        ::GetCurrentSeasonResponse* response) override;

    grpc::Status GetSeasonTasks(
        grpc::ServerContext* context,
        const ::GetSeasonTasksRequest* request,
        ::GetSeasonTasksResponse* response) override;

    grpc::Status CompleteTask(
        grpc::ServerContext* context,
        const ::CompleteTaskRequest* request,
        ::CompleteTaskResponse* response) override;

    grpc::Status GetLeaderboard(
        grpc::ServerContext* context,
        const ::GetLeaderboardRequest* request,
        ::GetLeaderboardResponse* response) override;
};