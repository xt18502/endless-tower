#include "SteamManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include <chrono>
#include <sstream>

SteamManager& SteamManager::Instance()
{
    static SteamManager instance;
    return instance;
}

bool SteamManager::Initialize()
{
    LoadAchievementDefinitions();
    LOG_INFO("SteamManager initialized with {} achievements", achievement_definitions_.size());
    return true;
}

void SteamManager::Shutdown()
{
    achievement_definitions_.clear();
    LOG_INFO("SteamManager shutdown");
}

void SteamManager::LoadAchievementDefinitions()
{
    auto ach1 = std::make_shared<AchievementInfo>();
    ach1->achievement_id = "FIRST_FLOOR";
    ach1->achievement_name = "First Step";
    ach1->description = "Reach floor 1";
    achievement_definitions_["FIRST_FLOOR"] = ach1;

    auto ach2 = std::make_shared<AchievementInfo>();
    ach2->achievement_id = "FLOOR_10";
    ach2->achievement_name = "Tower Climber";
    ach2->description = "Reach floor 10";
    achievement_definitions_["FLOOR_10"] = ach2;

    auto ach3 = std::make_shared<AchievementInfo>();
    ach3->achievement_id = "FLOOR_50";
    ach3->achievement_name = "Elite Climber";
    ach3->description = "Reach floor 50";
    achievement_definitions_["FLOOR_50"] = ach3;

    auto ach4 = std::make_shared<AchievementInfo>();
    ach4->achievement_id = "FIRST_SKILL";
    ach4->achievement_name = "Skill Master";
    ach4->description = "Equip your first skill";
    achievement_definitions_["FIRST_SKILL"] = ach4;
}

bool SteamManager::ValidateSteamSession(uint64_t steam_id, const std::string& session_token)
{
    if (steam_id == 0 || session_token.empty())
        return false;

    return session_token.length() > 10;
}

bool SteamManager::UnlockAchievement(uint64_t steam_id, const std::string& achievement_id)
{
    if (achievement_definitions_.find(achievement_id) == achievement_definitions_.end())
        return false;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO player_achievements (steam_id, achievement_id, unlocked, unlock_time) VALUES ("
        << steam_id << ", '" << achievement_id << "', 1, " << GetCurrentTimestamp()
        << ") ON DUPLICATE KEY UPDATE unlocked = 1, unlock_time = " << GetCurrentTimestamp();

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (success)
    {
        LOG_INFO("Achievement unlocked: steam_id={}, achievement={}", steam_id, achievement_id);
    }

    return success;
}

bool SteamManager::UpdateSteamLeaderboard(uint64_t steam_id, const std::string& leaderboard_name, int32_t score)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO steam_leaderboards (steam_id, leaderboard_name, score, update_time) VALUES ("
        << steam_id << ", '" << leaderboard_name << "', " << score << ", " << GetCurrentTimestamp()
        << ") ON DUPLICATE KEY UPDATE score = " << score << ", update_time = " << GetCurrentTimestamp();

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    return success;
}

std::vector<std::shared_ptr<AchievementInfo>> SteamManager::GetPlayerAchievements(uint64_t steam_id)
{
    std::vector<std::shared_ptr<AchievementInfo>> result;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return result;

    std::ostringstream sql;
    sql << "SELECT achievement_id, unlock_time FROM player_achievements WHERE steam_id = " << steam_id << " AND unlocked = 1";

    std::unordered_map<std::string, uint64_t> unlocked_achievements;

    if (db->Query(sql.str()))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = mysql_fetch_row(db->GetResult());
            unlocked_achievements[row[0]] = std::stoull(row[1]);
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));

    for (const auto& pair : achievement_definitions_)
    {
        auto ach = std::make_shared<AchievementInfo>(*pair.second);
        if (unlocked_achievements.find(ach->achievement_id) != unlocked_achievements.end())
        {
            ach->unlocked = true;
            ach->unlock_time = unlocked_achievements[ach->achievement_id];
        }
        result.push_back(ach);
    }

    return result;
}

bool SteamManager::SyncCloudSave(uint64_t steam_id, const std::string& save_data)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO player_cloud_saves (steam_id, save_data, update_time) VALUES ("
        << steam_id << ", '" << save_data << "', " << GetCurrentTimestamp()
        << ") ON DUPLICATE KEY UPDATE save_data = '" << save_data << "', update_time = " << GetCurrentTimestamp();

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    return success;
}
uint64_t SteamManager::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
