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

    grpc::Status UpdateTaskProgress(
        grpc::ServerContext* context,
        const ::SeasonService::UpdateTaskProgressRequest* request,
        ::SeasonService::UpdateTaskProgressResponse* response) override;

    grpc::Status GetLeaderboard(
        grpc::ServerContext* context,
        const ::SeasonService::GetLeaderboardRequest* request,
        ::SeasonService::GetLeaderboardResponse* response) override;

    grpc::Status AddSeasonPoints(
        grpc::ServerContext* context,
        const ::SeasonService::AddSeasonPointsRequest* request,
        ::SeasonService::AddSeasonPointsResponse* response) override;

    grpc::Status GetSeasonSnapshot(
        grpc::ServerContext* context,
        const ::SeasonService::GetSeasonSnapshotRequest* request,
        ::SeasonService::GetSeasonSnapshotResponse* response) override;

    grpc::Status ClaimReward(
        grpc::ServerContext* context,
        const ::SeasonService::ClaimRewardRequest* request,
        ::SeasonService::ClaimRewardResponse* response) override;

    grpc::Status GetClaimState(
        grpc::ServerContext* context,
        const ::SeasonService::GetClaimStateRequest* request,
        ::SeasonService::GetClaimStateResponse* response) override;

    // 编排第 1 步：step=0 表示执行完整 9 步编排（运营/定时器入口），step>0 只执行冻结
    grpc::Status FreezeSeason(
        grpc::ServerContext* context,
        const ::SeasonService::FreezeSeasonRequest* request,
        ::SeasonService::FreezeSeasonResponse* response) override;

    // 编排第 2 步：写入 rank_no
    grpc::Status SnapshotRanking(
        grpc::ServerContext* context,
        const ::SeasonService::SnapshotRankingRequest* request,
        ::SeasonService::SnapshotRankingResponse* response) override;

    // 编排第 3 步：生成领奖单
    grpc::Status GenerateRewardClaims(
        grpc::ServerContext* context,
        const ::SeasonService::GenerateRewardClaimsRequest* request,
        ::SeasonService::GenerateRewardClaimsResponse* response) override;

    // 编排第 9 步：开启新赛季
    grpc::Status OpenNextSeason(
        grpc::ServerContext* context,
        const ::SeasonService::OpenNextSeasonRequest* request,
        ::SeasonService::OpenNextSeasonResponse* response) override;
};
