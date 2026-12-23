#pragma once

#include "ISteamGateway.h"

#include <memory>

// 默认网关：仓库没有 Steamworks SDK，所有调用明确返回不可用，不伪造成功。
class UnavailableSteamGateway final : public ISteamGateway
{
public:
    bool Available() const override { return false; }

    SteamSessionValidation ValidateSession(uint64_t steam_id, const std::string& session_token,
                                           std::string* error) override;
    bool UnlockAchievement(uint64_t steam_id, const std::string& achievement_id,
                           std::string* error) override;
    bool UpdateLeaderboard(uint64_t steam_id, const std::string& leaderboard_name, int32_t score,
                           std::string* error) override;
    bool SyncCloudSave(uint64_t steam_id, const std::string& save_data,
                       std::string* error) override;
};

// 可插拔装配点：当前固定返回不可用网关；接入 Steamworks SDK 后在此替换实现。
std::shared_ptr<ISteamGateway> CreateSteamGateway();
