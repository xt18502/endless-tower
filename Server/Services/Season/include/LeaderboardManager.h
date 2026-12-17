#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

struct LeaderboardEntry
{
    uint64_t steam_id;
    std::string player_name;
    uint32_t rank;
    uint32_t floor_reached;
    uint32_t score;
};

class LeaderboardManager
{
public:
    static LeaderboardManager& Instance();

    bool Initialize();
    void Shutdown();

    bool UpdatePlayerScore(uint64_t steam_id, uint32_t floor_reached);
    std::vector<LeaderboardEntry> GetTopPlayers(uint32_t limit);
    std::vector<LeaderboardEntry> GetPlayerRankRange(uint64_t steam_id, uint32_t range);

    uint32_t GetPlayerRank(uint64_t steam_id);

private:
    LeaderboardManager() = default;
    ~LeaderboardManager() = default;
    LeaderboardManager(const LeaderboardManager&) = delete;
    LeaderboardManager& operator=(const LeaderboardManager&) = delete;

    void RefreshLeaderboard();

    std::unordered_map<uint64_t, LeaderboardEntry> leaderboard_;
};