#include "LeaderboardManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/RedisPool.h"
#include <algorithm>

LeaderboardManager& LeaderboardManager::Instance()
{
    static LeaderboardManager instance;
    return instance;
}

bool LeaderboardManager::Initialize()
{
    LOG_INFO("LeaderboardManager initialized");
    return true;
}

void LeaderboardManager::Shutdown()
{
    leaderboard_.clear();
    LOG_INFO("LeaderboardManager shutdown");
}

bool LeaderboardManager::UpdatePlayerScore(uint64_t steam_id, uint32_t floor_reached)
{
    uint32_t score = floor_reached * 100;

    auto it = leaderboard_.find(steam_id);
    if (it != leaderboard_.end())
    {
        if (floor_reached > it->second.floor_reached)
        {
            it->second.floor_reached = floor_reached;
            it->second.score = score;
        }
    }
    else
    {
        LeaderboardEntry entry;
        entry.steam_id = steam_id;
        entry.floor_reached = floor_reached;
        entry.score = score;
        entry.rank = 0;
        entry.player_name = "Player_" + std::to_string(steam_id);
        leaderboard_[steam_id] = entry;
    }

    RedisPool::Instance().ZAdd("leaderboard", score, std::to_string(steam_id));

    RefreshLeaderboard();
    return true;
}

std::vector<LeaderboardEntry> LeaderboardManager::GetTopPlayers(uint32_t limit)
{
    std::vector<LeaderboardEntry> result;

    auto entries = RedisPool::Instance().ZRange("leaderboard", 0, limit - 1);
    uint32_t rank = 1;
    for (const auto& steam_id_str : entries)
    {
        uint64_t steam_id = std::stoull(steam_id_str);
        auto it = leaderboard_.find(steam_id);
        if (it != leaderboard_.end())
        {
            it->second.rank = rank++;
            result.push_back(it->second);
        }
    }

    return result;
}

std::vector<LeaderboardEntry> LeaderboardManager::GetPlayerRankRange(uint64_t steam_id, uint32_t range)
{
    std::vector<LeaderboardEntry> result;

    uint32_t player_rank = GetPlayerRank(steam_id);
    if (player_rank == 0) return result;

    int64_t start_rank = std::max(1, static_cast<int>(player_rank - range / 2));
    int64_t end_rank = start_rank + range - 1;

    auto entries = RedisPool::Instance().ZRange("leaderboard", start_rank - 1, end_rank - 1);
    uint32_t rank = start_rank;
    for (const auto& steam_id_str : entries)
    {
        uint64_t sid = std::stoull(steam_id_str);
        auto it = leaderboard_.find(sid);
        if (it != leaderboard_.end())
        {
            it->second.rank = rank++;
            result.push_back(it->second);
        }
    }

    return result;
}

uint32_t LeaderboardManager::GetPlayerRank(uint64_t steam_id)
{
    auto rank = RedisPool::Instance().ZRank("leaderboard", std::to_string(steam_id));
    return rank.has_value() ? static_cast<uint32_t>(rank.value() + 1) : 0;
}

void LeaderboardManager::RefreshLeaderboard()
{
    std::vector<std::pair<uint64_t, uint32_t>> sorted_entries;

    for (const auto& pair : leaderboard_)
    {
        sorted_entries.push_back({pair.first, pair.second.score});
    }

    std::sort(sorted_entries.begin(), sorted_entries.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });

    uint32_t rank = 1;
    for (const auto& entry : sorted_entries)
    {
        auto it = leaderboard_.find(entry.first);
        if (it != leaderboard_.end())
        {
            it->second.rank = rank++;
        }
    }
}