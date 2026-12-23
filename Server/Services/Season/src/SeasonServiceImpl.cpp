#include "SeasonServiceImpl.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

SeasonServiceImpl::SeasonServiceImpl(std::shared_ptr<ISeasonRepository> repository,
                                     std::shared_ptr<const SeasonCatalog> catalog)
    : repository_(std::move(repository)), catalog_(std::move(catalog))
{
}

const SeasonDefinition* SeasonServiceImpl::ResolveSeason(uint32_t season_id) const
{
    if (!catalog_)
    {
        return nullptr;
    }
    if (season_id == 0)
    {
        return catalog_->Current();
    }
    return catalog_->Find(season_id);
}

grpc::Status SeasonServiceImpl::GetCurrentSeason(
    grpc::ServerContext* /*context*/,
    const ::SeasonService::GetCurrentSeasonRequest* /*request*/,
    ::SeasonService::GetCurrentSeasonResponse* response)
{
    const SeasonDefinition* season = ResolveSeason(0);
    if (season == nullptr)
    {
        LOG_ERROR("GetCurrentSeason: no current season configured");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_season_id(season->season_id);
    response->set_season_name(season->season_name);
    response->set_start_time(season->start_time);
    response->set_end_time(season->end_time);
    response->set_is_active(season->IsRunning(GetCurrentTimestamp()));
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetSeasonTasks(
    grpc::ServerContext* /*context*/,
    const ::SeasonService::GetSeasonTasksRequest* request,
    ::SeasonService::GetSeasonTasksResponse* response)
{
    if (request->steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const SeasonDefinition* season = ResolveSeason(request->season_id());
    if (season == nullptr)
    {
        response->set_error_code(request->season_id() == 0 ? ErrorCode::SERVICE_UNAVAILABLE
                                                           : ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    std::vector<SeasonTaskProgressRecord> progress;
    if (!repository_->LoadTaskProgress(request->steam_id(), season->season_id, &progress))
    {
        LOG_ERROR("GetSeasonTasks: load progress failed, steam_id={}, season_id={}",
                  request->steam_id(), season->season_id);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    std::unordered_map<uint32_t, SeasonTaskProgressRecord> progress_by_task;
    for (const auto& record : progress)
    {
        progress_by_task[record.task_id] = record;
    }

    // 任务列表以配置为准；没有进度行的任务返回 0 进度，不写入占位数据
    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& definition : season->tasks)
    {
        auto* task = response->add_tasks();
        task->set_task_id(definition.task_id);
        task->set_task_name(definition.task_name);
        task->set_task_type(definition.task_type);
        task->set_target_value(definition.target_value);

        const auto it = progress_by_task.find(definition.task_id);
        if (it != progress_by_task.end())
        {
            task->set_progress(it->second.progress);
            task->set_completed(it->second.completed);
        }
        else
        {
            task->set_progress(0);
            task->set_completed(false);
        }
    }
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::CompleteTask(
    grpc::ServerContext* /*context*/,
    const ::SeasonService::CompleteTaskRequest* request,
    ::SeasonService::CompleteTaskResponse* response)
{
    if (request->steam_id() == 0 || request->task_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const SeasonDefinition* season = ResolveSeason(0);
    if (season == nullptr)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    if (!season->IsRunning(now))
    {
        LOG_WARN("CompleteTask rejected: season {} is not running", season->season_id);
        response->set_error_code(ErrorCode::INVALID_REQUEST);
        return grpc::Status::OK;
    }

    const SeasonTaskDefinition* task = season->FindTask(request->task_id());
    if (task == nullptr)
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    // proto 没有幂等键：按 (steam_id, season_id, task_id) 幂等。
    // 重复请求返回首次结果（error_code 相同），已完成的行不会被二次改写。
    if (!repository_->ClaimTask(request->steam_id(), season->season_id, *task, now))
    {
        LOG_ERROR("CompleteTask: persist failed, steam_id={}, season_id={}, task_id={}",
                  request->steam_id(), season->season_id, task->task_id);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    LOG_INFO("CompleteTask: steam_id={}, season_id={}, task_id={}", request->steam_id(),
             season->season_id, task->task_id);
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetLeaderboard(
    grpc::ServerContext* /*context*/,
    const ::SeasonService::GetLeaderboardRequest* /*request*/,
    ::SeasonService::GetLeaderboardResponse* response)
{
    const SeasonDefinition* season = ResolveSeason(0);
    if (season == nullptr)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    std::vector<SeasonLeaderboardRecord> rows;
    if (!repository_->LoadLeaderboard(season->season_id, SEASON_LEADERBOARD_DEFAULT_LIMIT, &rows))
    {
        LOG_ERROR("GetLeaderboard: load failed, season_id={}", season->season_id);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    uint32_t rank = 1;
    for (const auto& row : rows)
    {
        // rank 由真实榜单行的排序位置得出；没有榜单行时不返回任何条目
        auto* entry = response->add_entries();
        entry->set_steam_id(row.steam_id);
        entry->set_player_name(row.player_name);
        entry->set_rank(rank++);
        entry->set_floor_reached(row.floor_reached);
        entry->set_score(row.score);
    }
    return grpc::Status::OK;
}
