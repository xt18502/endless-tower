#include "SeasonServiceImpl.h"
#include "SeasonManager.h"
#include "LeaderboardManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

SeasonServiceImpl::SeasonServiceImpl()
{
}

SeasonServiceImpl::~SeasonServiceImpl()
{
}

grpc::Status SeasonServiceImpl::GetCurrentSeason(
    grpc::ServerContext* context,
    const ::SeasonService::GetCurrentSeasonRequest* request,
    ::SeasonService::GetCurrentSeasonResponse* response)
{
    LOG_INFO("GetCurrentSeason request");

    auto season = SeasonManager::Instance().GetCurrentSeason();
    if (!season)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_season_id(season->season_id);
    response->set_season_name(season->season_name);
    response->set_start_time(season->start_time);
    response->set_end_time(season->end_time);
    response->set_is_active(season->is_active);

    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetSeasonTasks(
    grpc::ServerContext* context,
    const ::SeasonService::GetSeasonTasksRequest* request,
    ::SeasonService::GetSeasonTasksResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t season_id = request->season_id();

    LOG_INFO("GetSeasonTasks request: steam_id={}, season_id={}", steam_id, season_id);

    auto tasks = SeasonManager::Instance().GetSeasonTasks(steam_id, season_id);

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& task : tasks)
    {
        auto* t = response->add_tasks();
        t->set_task_id(task->task_id);
        t->set_task_name(task->task_name);
        t->set_task_type(task->task_type);
        t->set_target_value(task->target_value);
        t->set_progress(task->progress);
        t->set_completed(task->completed);
    }

    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::CompleteTask(
    grpc::ServerContext* context,
    const ::SeasonService::CompleteTaskRequest* request,
    ::SeasonService::CompleteTaskResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t task_id = request->task_id();

    LOG_INFO("CompleteTask request: steam_id={}, task_id={}", steam_id, task_id);

    if (SeasonManager::Instance().CompleteTask(steam_id, task_id))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetLeaderboard(
    grpc::ServerContext* context,
    const ::SeasonService::GetLeaderboardRequest* request,
    ::SeasonService::GetLeaderboardResponse* response)
{
    LOG_INFO("GetLeaderboard request");

    auto entries = LeaderboardManager::Instance().GetTopPlayers(100);

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& entry : entries)
    {
        auto* e = response->add_entries();
        e->set_steam_id(entry.steam_id);
        e->set_player_name(entry.player_name);
        e->set_rank(entry.rank);
        e->set_floor_reached(entry.floor_reached);
        e->set_score(entry.score);
    }

    return grpc::Status::OK;
}