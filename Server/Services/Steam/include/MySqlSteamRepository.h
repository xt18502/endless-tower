#pragma once

#include "ISteamRepository.h"

// MySQL 实现：steam_session（011）+ schema.sql 已有的
// player_achievements / steam_leaderboards / player_cloud_saves。
class MySqlSteamRepository final : public ISteamRepository
{
public:
    const char* Name() const override { return "mysql"; }

    bool SaveSession(const SteamSessionRecord& record) override;
    bool HasActiveSession(uint64_t steam_id, const std::string& token_hash,
                          uint64_t now) override;

    bool SaveAchievement(uint64_t steam_id, const std::string& achievement_id,
                         uint64_t unlock_time) override;
    bool SaveLeaderboard(uint64_t steam_id, const std::string& leaderboard_name, int32_t score,
                         uint64_t update_time) override;
    bool SaveCloudSave(uint64_t steam_id, const std::string& save_data,
                       uint64_t update_time) override;
};
