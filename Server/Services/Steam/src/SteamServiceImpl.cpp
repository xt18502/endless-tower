#include "SteamServiceImpl.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <openssl/sha.h>

#include <cstdint>
#include <utility>

SteamServiceImpl::SteamServiceImpl(std::shared_ptr<ISteamRepository> repository,
                                   std::shared_ptr<ISteamGateway> gateway,
                                   std::string internal_token, uint32_t session_ttl_seconds)
    : repository_(std::move(repository)),
      gateway_(std::move(gateway)),
      guard_(std::move(internal_token)),
      session_ttl_seconds_(session_ttl_seconds == 0 ? STEAM_SESSION_TTL_SECONDS
                                                   : session_ttl_seconds)
{
}

std::string SteamServiceImpl::HashToken(const std::string& token)
{
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(token.data()), token.size(), digest);

    static const char* kHex = "0123456789abcdef";
    std::string result;
    result.reserve(STEAM_SESSION_TOKEN_HASH_LENGTH);
    for (unsigned char byte : digest)
    {
        result.push_back(kHex[byte >> 4]);
        result.push_back(kHex[byte & 0x0F]);
    }
    return result;
}

bool SteamServiceImpl::RejectIfNotAllowed(grpc::ServerContext* context, const char* method,
                                          grpc::Status* status) const
{
    if (guard_.IsInternalCallAllowed(context))
    {
        return false;
    }

    LOG_WARN("{} rejected: caller='{}' (CALLER_NOT_ALLOWED)", method, guard_.CallerName(context));
    *status = grpc::Status(grpc::StatusCode::PERMISSION_DENIED, SteamCallGuard::kRejectedReason);
    return true;
}

grpc::Status SteamServiceImpl::ValidateSession(
    grpc::ServerContext* /*context*/,
    const ::SteamService::ValidateSessionRequest* request,
    ::SteamService::ValidateSessionResponse* response)
{
    response->set_valid(false);

    if (request->steam_id() == 0 || request->session_token().empty() ||
        request->session_token().size() > STEAM_SESSION_TOKEN_MAX_LENGTH)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    if (!repository_ || !gateway_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    const std::string token_hash = HashToken(request->session_token());

    // 1) 本地会话表命中：已落库的会话不再依赖 Steam 网关
    if (repository_->HasActiveSession(request->steam_id(), token_hash, now))
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_valid(true);
        return grpc::Status::OK;
    }

    // 2) 未命中且网关未配置：明确不可用，绝不返回 valid=true
    if (!gateway_->Available())
    {
        LOG_WARN("ValidateSession unavailable: no local session and Steam gateway is not configured, "
                 "steam_id={}",
                 request->steam_id());
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    std::string error;
    const SteamSessionValidation result =
        gateway_->ValidateSession(request->steam_id(), request->session_token(), &error);

    if (result == SteamSessionValidation::kInvalid)
    {
        response->set_error_code(ErrorCode::UNAUTHORIZED);
        return grpc::Status::OK;
    }
    if (result != SteamSessionValidation::kValid)
    {
        LOG_ERROR("ValidateSession: Steam gateway failed, steam_id={}, error={}",
                  request->steam_id(), error);
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    SteamSessionRecord session;
    session.steam_id = request->steam_id();
    session.token_hash = token_hash;
    session.issued_at = now;
    session.expires_at = now + session_ttl_seconds_;
    session.last_seen_at = now;
    session.revoked = false;

    if (!repository_->SaveSession(session))
    {
        LOG_ERROR("ValidateSession: persist session failed, steam_id={}", request->steam_id());
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_valid(true);
    LOG_INFO("ValidateSession: session persisted, steam_id={}, expires_at={}",
             request->steam_id(), session.expires_at);
    return grpc::Status::OK;
}

grpc::Status SteamServiceImpl::UnlockAchievement(
    grpc::ServerContext* context,
    const ::SteamService::UnlockAchievementRequest* request,
    ::SteamService::UnlockAchievementResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotAllowed(context, "UnlockAchievement", &denied))
    {
        return denied;
    }

    if (!repository_ || !gateway_ || !gateway_->Available())
    {
        LOG_WARN("UnlockAchievement rejected: Steam gateway is unavailable");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const std::string& achievement_id = request->achievement_id();
    if (request->steam_id() == 0 || achievement_id.empty() ||
        achievement_id.size() > STEAM_ACHIEVEMENT_ID_MAX_LENGTH)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    std::string error;
    if (!gateway_->UnlockAchievement(request->steam_id(), achievement_id, &error))
    {
        LOG_ERROR("UnlockAchievement: Steam gateway failed, steam_id={}, achievement={}, error={}",
                  request->steam_id(), achievement_id, error);
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    if (!repository_->SaveAchievement(request->steam_id(), achievement_id, now))
    {
        LOG_ERROR("UnlockAchievement: persist failed, steam_id={}, achievement={}",
                  request->steam_id(), achievement_id);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    LOG_INFO("UnlockAchievement: steam_id={}, achievement={}", request->steam_id(), achievement_id);
    return grpc::Status::OK;
}

grpc::Status SteamServiceImpl::UpdateLeaderboard(
    grpc::ServerContext* context,
    const ::SteamService::UpdateLeaderboardRequest* request,
    ::SteamService::UpdateLeaderboardResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotAllowed(context, "UpdateLeaderboard", &denied))
    {
        return denied;
    }

    if (!repository_ || !gateway_ || !gateway_->Available())
    {
        LOG_WARN("UpdateLeaderboard rejected: Steam gateway is unavailable");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const std::string& leaderboard_name = request->leaderboard_name();
    if (request->steam_id() == 0 || leaderboard_name.empty() ||
        leaderboard_name.size() > STEAM_LEADERBOARD_NAME_MAX_LENGTH)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    std::string error;
    if (!gateway_->UpdateLeaderboard(request->steam_id(), leaderboard_name, request->score(),
                                     &error))
    {
        LOG_ERROR("UpdateLeaderboard: Steam gateway failed, steam_id={}, leaderboard={}, error={}",
                  request->steam_id(), leaderboard_name, error);
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    if (!repository_->SaveLeaderboard(request->steam_id(), leaderboard_name, request->score(), now))
    {
        LOG_ERROR("UpdateLeaderboard: persist failed, steam_id={}, leaderboard={}",
                  request->steam_id(), leaderboard_name);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    LOG_INFO("UpdateLeaderboard: steam_id={}, leaderboard={}, score={}", request->steam_id(),
             leaderboard_name, request->score());
    return grpc::Status::OK;
}

grpc::Status SteamServiceImpl::SyncCloudSave(
    grpc::ServerContext* /*context*/,
    const ::SteamService::SyncCloudSaveRequest* request,
    ::SteamService::SyncCloudSaveResponse* response)
{
    // 客户端偏好/键位存档入口；网关未配置时明确不可用，不返回假成功
    if (!repository_ || !gateway_ || !gateway_->Available())
    {
        LOG_WARN("SyncCloudSave rejected: Steam gateway is unavailable");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    if (request->steam_id() == 0 || request->save_data().empty() ||
        request->save_data().size() > STEAM_MAX_SAVE_DATA_BYTES)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    std::string error;
    if (!gateway_->SyncCloudSave(request->steam_id(), request->save_data(), &error))
    {
        LOG_ERROR("SyncCloudSave: Steam gateway failed, steam_id={}, error={}",
                  request->steam_id(), error);
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    if (!repository_->SaveCloudSave(request->steam_id(), request->save_data(), now))
    {
        LOG_ERROR("SyncCloudSave: persist failed, steam_id={}", request->steam_id());
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    LOG_INFO("SyncCloudSave: steam_id={}, bytes={}", request->steam_id(),
             request->save_data().size());
    return grpc::Status::OK;
}
