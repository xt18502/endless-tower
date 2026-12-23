#pragma once

#include <cstdint>
#include <string>

// Steam 平台网关：仓库不含 Steamworks SDK，运行时的默认实现是 UnavailableSteamGateway。
// 接入 SDK 时只替换本接口的实现，业务层与落库逻辑不需要改动。
enum class SteamSessionValidation
{
    kValid,
    kInvalid,
    kUnavailable,
};

class ISteamGateway
{
public:
    virtual ~ISteamGateway() = default;

    virtual bool Available() const = 0;

    virtual SteamSessionValidation ValidateSession(uint64_t steam_id,
                                                   const std::string& session_token,
                                                   std::string* error) = 0;
    virtual bool UnlockAchievement(uint64_t steam_id, const std::string& achievement_id,
                                   std::string* error) = 0;
    virtual bool UpdateLeaderboard(uint64_t steam_id, const std::string& leaderboard_name,
                                   int32_t score, std::string* error) = 0;
    virtual bool SyncCloudSave(uint64_t steam_id, const std::string& save_data,
                               std::string* error) = 0;
};
