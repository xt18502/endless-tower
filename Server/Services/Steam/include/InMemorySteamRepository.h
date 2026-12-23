#pragma once

#include "ISteamRepository.h"

#include <map>
#include <optional>
#include <string>
#include <utility>

// 无 MySQL 时的降级实现；进程退出后数据不保留，启动日志会明确提示。
class InMemorySteamRepository final : public ISteamRepository
{
public:
    const char* Name() const override { return "memory"; }

    bool SaveSession(const SteamSessionRecord& record) override;
    bool HasActiveSession(uint64_t steam_id, const std::string& token_hash,
                          uint64_t now) override;

    bool SaveAchievement(uint64_t steam_id, const std::string& achievement_id,
                         uint64_t unlock_time) override;
    bool SaveLeaderboard(uint64_t steam_id, const std::string& leaderboard_name, int32_t score,
                         uint64_t update_time) override;
    bool SaveCloudSave(uint64_t steam_id, const std::string& save_data,
                       uint64_t update_time) override;

    // 测试观测用只读视图
    size_t SessionCount() const { return sessions_.size(); }
    std::optional<SteamAchievementRecord> FindAchievement(uint64_t steam_id,
                                                          const std::string& achievement_id) const;
    std::optional<SteamLeaderboardRecord> FindLeaderboard(uint64_t steam_id,
                                                          const std::string& leaderboard_name) const;
    std::optional<SteamCloudSaveRecord> FindCloudSave(uint64_t steam_id) const;

private:
    using SessionKey = std::pair<uint64_t, std::string>;  // steam_id, token_hash
    using AchievementKey = std::pair<uint64_t, std::string>;
    using LeaderboardKey = std::pair<uint64_t, std::string>;

    std::map<SessionKey, SteamSessionRecord> sessions_;
    std::map<AchievementKey, SteamAchievementRecord> achievements_;
    std::map<LeaderboardKey, SteamLeaderboardRecord> leaderboards_;
    std::map<uint64_t, SteamCloudSaveRecord> cloud_saves_;
};
