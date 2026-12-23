#pragma once

#include "ISeasonRepository.h"
#include "SeasonCatalog.h"

#include "season.grpc.pb.h"

#include <memory>

// 8005 SeasonService：赛季日历、赛季任务领取与只读榜单。
// - 赛季/任务定义来自 Config/season_config.json（SeasonCatalog）；
// - 任务进度落 MySQL 的 season_tasks（无库降级为内存实现）；
// - 榜单只读 season_leaderboard，按层数 + ranked_seed 排序，不在服务端编造榜单行。
class SeasonServiceImpl final : public ::SeasonService::SeasonService::Service
{
public:
    SeasonServiceImpl(std::shared_ptr<ISeasonRepository> repository,
                      std::shared_ptr<const SeasonCatalog> catalog);
    ~SeasonServiceImpl() override = default;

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

private:
    // season_id=0 表示当前赛季；显式赛季未配置时返回 nullptr
    const SeasonDefinition* ResolveSeason(uint32_t season_id) const;

    std::shared_ptr<ISeasonRepository> repository_;
    std::shared_ptr<const SeasonCatalog> catalog_;
};
