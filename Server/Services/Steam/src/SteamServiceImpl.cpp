#include "SteamServiceImpl.h"
#include "SteamManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

SteamServiceImpl::SteamServiceImpl()
{
}

SteamServiceImpl::~SteamServiceImpl()
{
}

grpc::Status SteamServiceImpl::ValidateSession(
    grpc::ServerContext* context,
    const ::SteamService::ValidateSessionRequest* request,
    ::SteamService::ValidateSessionResponse* response)
{
    uint64_t steam_id = request->steam_id();
    const std::string& session_token = request->session_token();

    LOG_INFO("ValidateSession request: steam_id={}", steam_id);

    if (SteamManager::Instance().ValidateSteamSession(steam_id, session_token))
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_valid(true);
    }
    else
    {
        response->set_error_code(ErrorCode::UNAUTHORIZED);
        response->set_valid(false);
    }

    return grpc::Status::OK;
}

grpc::Status SteamServiceImpl::UnlockAchievement(
    grpc::ServerContext* context,
    const ::SteamService::UnlockAchievementRequest* request,
    ::SteamService::UnlockAchievementResponse* response)
{
    uint64_t steam_id = request->steam_id();
    const std::string& achievement_id = request->achievement_id();

    LOG_INFO("UnlockAchievement request: steam_id={}, achievement={}", steam_id, achievement_id);

    if (SteamManager::Instance().UnlockAchievement(steam_id, achievement_id))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status SteamServiceImpl::UpdateLeaderboard(
    grpc::ServerContext* context,
    const ::SteamService::UpdateLeaderboardRequest* request,
    ::SteamService::UpdateLeaderboardResponse* response)
{
    uint64_t steam_id = request->steam_id();
    const std::string& leaderboard_name = request->leaderboard_name();
    int32_t score = request->score();

    LOG_INFO("UpdateLeaderboard request: steam_id={}, leaderboard={}, score={}",
             steam_id, leaderboard_name, score);

    if (SteamManager::Instance().UpdateSteamLeaderboard(steam_id, leaderboard_name, score))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status SteamServiceImpl::SyncCloudSave(
    grpc::ServerContext* context,
    const ::SteamService::SyncCloudSaveRequest* request,
    ::SteamService::SyncCloudSaveResponse* response)
{
    uint64_t steam_id = request->steam_id();
    const std::string& save_data = request->save_data();

    LOG_INFO("SyncCloudSave request: steam_id={}, data_size={}", steam_id, save_data.size());

    if (SteamManager::Instance().SyncCloudSave(steam_id, save_data))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}