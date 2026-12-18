#pragma once

#include "season.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

class SeasonServiceImpl final : public ::SeasonService::SeasonService::Service
{
public:
    SeasonServiceImpl();
    ~SeasonServiceImpl() override;

    grpc::Status GetCurrentSeason(
        grpc::ServerContext* context,
        const ::SeasonService::GetCurrentSeasonRequest* request,
        ::SeasonService::GetCurrentSeasonResponse* response) override;

    grpc::Status GetSeasonTasks(
        grpc::ServerContext* context,
        const ::SeasonService::GetSeasonTasksRequest* request,
        ::SeasonService::GetSeasonTasksResponse* response) override;

    grpc::Status CompleteTask(
        grpc::ServerContext* context,
        const ::SeasonService::CompleteTaskRequest* request,
        ::SeasonService::CompleteTaskResponse* response) override;

    grpc::Status GetLeaderboard(
        grpc::ServerContext* context,
        const ::SeasonService::GetLeaderboardRequest* request,
        ::SeasonService::GetLeaderboardResponse* response) override;
};
