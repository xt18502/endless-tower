#include "InMemorySteamRepository.h"

bool InMemorySteamRepository::SaveSession(const SteamSessionRecord& record)
{
    sessions_[SessionKey{record.steam_id, record.token_hash}] = record;
    return true;
}

bool InMemorySteamRepository::HasActiveSession(uint64_t steam_id, const std::string& token_hash,
                                               uint64_t now)
{
    const auto it = sessions_.find(SessionKey{steam_id, token_hash});
    if (it == sessions_.end())
    {
        return false;
    }
    return !it->second.revoked && it->second.expires_at > now;
}

bool InMemorySteamRepository::SaveAchievement(uint64_t steam_id, const std::string& achievement_id,
                                              uint64_t unlock_time)
{
    const AchievementKey key{steam_id, achievement_id};
    auto it = achievements_.find(key);
    if (it == achievements_.end())
    {
        SteamAchievementRecord record;
        record.steam_id = steam_id;
        record.achievement_id = achievement_id;
        record.unlock_time = unlock_time;
        achievements_.emplace(key, record);
    }
    // 已解锁的重复请求保留首次解锁时间
    return true;
}

bool InMemorySteamRepository::SaveLeaderboard(uint64_t steam_id,
                                              const std::string& leaderboard_name, int32_t score,
                                              uint64_t update_time)
{
    SteamLeaderboardRecord record;
    record.steam_id = steam_id;
    record.leaderboard_name = leaderboard_name;
    record.score = score;
    record.update_time = update_time;
    leaderboards_[LeaderboardKey{steam_id, leaderboard_name}] = record;
    return true;
}

bool InMemorySteamRepository::SaveCloudSave(uint64_t steam_id, const std::string& save_data,
                                            uint64_t update_time)
{
    SteamCloudSaveRecord record;
    record.steam_id = steam_id;
    record.save_data = save_data;
    record.update_time = update_time;
    cloud_saves_[steam_id] = record;
    return true;
}

std::optional<SteamAchievementRecord> InMemorySteamRepository::FindAchievement(
    uint64_t steam_id, const std::string& achievement_id) const
{
    const auto it = achievements_.find(AchievementKey{steam_id, achievement_id});
    if (it == achievements_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::optional<SteamLeaderboardRecord> InMemorySteamRepository::FindLeaderboard(
    uint64_t steam_id, const std::string& leaderboard_name) const
{
    const auto it = leaderboards_.find(LeaderboardKey{steam_id, leaderboard_name});
    if (it == leaderboards_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::optional<SteamCloudSaveRecord> InMemorySteamRepository::FindCloudSave(uint64_t steam_id) const
{
    const auto it = cloud_saves_.find(steam_id);
    if (it == cloud_saves_.end())
    {
        return std::nullopt;
    }
    return it->second;
}
