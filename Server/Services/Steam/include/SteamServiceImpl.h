#pragma once

#include "ISteamGateway.h"
#include "ISteamRepository.h"
#include "SteamCallGuard.h"

#include "steam.grpc.pb.h"

#include <memory>
#include <string>

// 8007 SteamService：Steam 登录会话、成就、排行榜与云存档的平台适配。
// - 平台调用统一走 ISteamGateway（仓库无 SDK，默认 UnavailableSteamGateway）；
// - 网关不可用时一律返回 SERVICE_UNAVAILABLE(-7)，不返回假成功；
// - 会话校验先查本地 steam_session（token 只存 SHA-256），未命中且网关不可用返回 -7；
// - UnlockAchievement / UpdateLeaderboard 仅允许内部白名单调用，客户端直连被拒。
class SteamServiceImpl final : public ::SteamService::SteamService::Service
{
public:
    SteamServiceImpl(std::shared_ptr<ISteamRepository> repository,
                     std::shared_ptr<ISteamGateway> gateway, std::string internal_token,
                     uint32_t session_ttl_seconds = STEAM_SESSION_TTL_SECONDS);
    ~SteamServiceImpl() override = default;

    grpc::Status ValidateSession(
        grpc::ServerContext* context,
        const ::SteamService::ValidateSessionRequest* request,
        ::SteamService::ValidateSessionResponse* response) override;

    grpc::Status UnlockAchievement(
        grpc::ServerContext* context,
        const ::SteamService::UnlockAchievementRequest* request,
        ::SteamService::UnlockAchievementResponse* response) override;

    grpc::Status UpdateLeaderboard(
        grpc::ServerContext* context,
        const ::SteamService::UpdateLeaderboardRequest* request,
        ::SteamService::UpdateLeaderboardResponse* response) override;

    grpc::Status SyncCloudSave(
        grpc::ServerContext* context,
        const ::SteamService::SyncCloudSaveRequest* request,
        ::SteamService::SyncCloudSaveResponse* response) override;

private:
    bool RejectIfNotAllowed(grpc::ServerContext* context, const char* method,
                            grpc::Status* status) const;

    static std::string HashToken(const std::string& token);

    std::shared_ptr<ISteamRepository> repository_;
    std::shared_ptr<ISteamGateway> gateway_;
    SteamCallGuard guard_;
    uint32_t session_ttl_seconds_;
};
