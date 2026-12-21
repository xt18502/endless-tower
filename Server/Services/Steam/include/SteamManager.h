#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

struct AchievementInfo
{
    std::string achievement_id;
    std::string achievement_name;
    std::string description;
    bool unlocked;
    uint64_t unlock_time;
};

class SteamManager
{
public:
    static SteamManager& Instance();

    bool Initialize();
    void Shutdown();

    bool ValidateSteamSession(uint64_t steam_id, const std::string& session_token);
    bool UnlockAchievement(uint64_t steam_id, const std::string& achievement_id);

    bool UpdateSteamLeaderboard(uint64_t steam_id, const std::string& leaderboard_name, int32_t score);
    std::vector<std::shared_ptr<AchievementInfo>> GetPlayerAchievements(uint64_t steam_id);

    bool SyncCloudSave(uint64_t steam_id, const std::string& save_data);

private:
    SteamManager() = default;
    ~SteamManager() = default;
    SteamManager(const SteamManager&) = delete;
    SteamManager& operator=(const SteamManager&) = delete;

    std::unordered_map<std::string, std::shared_ptr<AchievementInfo>> achievement_definitions_;

    void LoadAchievementDefinitions();
    uint64_t GetCurrentTimestamp();
};