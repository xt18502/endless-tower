#include "SkillProficiencyManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include <chrono>
#include <sstream>

SkillProficiencyManager& SkillProficiencyManager::Instance()
{
    static SkillProficiencyManager instance;
    return instance;
}

bool SkillProficiencyManager::Initialize()
{
    BuildProficiencyTable();
    LOG_INFO("SkillProficiencyManager initialized");
    return true;
}

void SkillProficiencyManager::Shutdown()
{
    proficiency_table_.clear();
    LOG_INFO("SkillProficiencyManager shutdown");
}

void SkillProficiencyManager::BuildProficiencyTable()
{
    proficiency_table_.clear();
    proficiency_table_.reserve(max_proficiency_level_ + 1);

    for (uint32_t level = 1; level <= max_proficiency_level_; ++level)
    {
        ProficiencyData data;
        data.proficiency_level = level;
        data.exp_required = 100 * level * level;
        data.unlock_floor = level * 5;
        proficiency_table_.push_back(data);
    }
}

bool SkillProficiencyManager::AddProficiencyExp(uint64_t steam_id, uint32_t skill_id, uint32_t exp)
{
    auto proficiency = GetProficiency(steam_id, skill_id);
    if (!proficiency)
    {
        PlayerProficiency new_proficiency;
        new_proficiency.steam_id = steam_id;
        new_proficiency.skill_id = skill_id;
        new_proficiency.proficiency_level = 1;
        new_proficiency.current_exp = 0;
        new_proficiency.mastery_unlocked = false;
        new_proficiency.last_update_time = GetCurrentTimestamp();
        proficiency = std::make_shared<PlayerProficiency>(new_proficiency);
    }

    proficiency->current_exp += exp;

    while (proficiency->proficiency_level < max_proficiency_level_)
    {
        uint32_t required = GetRequiredExp(proficiency->proficiency_level);
        if (proficiency->current_exp >= required)
        {
            proficiency->proficiency_level++;
            proficiency->current_exp -= required;
        }
        else
        {
            break;
        }
    }

    proficiency->last_update_time = GetCurrentTimestamp();
    return SaveProficiency(*proficiency);
}

std::shared_ptr<PlayerProficiency> SkillProficiencyManager::GetProficiency(uint64_t steam_id, uint32_t skill_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return nullptr;

    std::ostringstream sql;
    sql << "SELECT steam_id, skill_id, proficiency_level, current_exp, mastery_unlocked, last_update_time "
        << "FROM player_proficiency WHERE steam_id = " << steam_id << " AND skill_id = " << skill_id;

    auto proficiency = std::make_shared<PlayerProficiency>();

    if (db->Query(sql.str()) && db->NextRow())
    {
        MYSQL_ROW row = mysql_fetch_row(db->GetResult());
        proficiency->steam_id = std::stoull(row[0]);
        proficiency->skill_id = std::stoul(row[1]);
        proficiency->proficiency_level = std::stoul(row[2]);
        proficiency->current_exp = std::stoul(row[3]);
        proficiency->mastery_unlocked = std::stoi(row[4]) == 1;
        proficiency->last_update_time = std::stoull(row[5]);

        db->FreeResult();
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return proficiency;
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return nullptr;
}

uint32_t SkillProficiencyManager::GetProficiencyLevel(uint32_t skill_id, uint32_t exp)
{
    uint32_t total_exp = 0;
    for (uint32_t level = 1; level <= max_proficiency_level_; ++level)
    {
        uint32_t required = GetRequiredExp(level);
        if (total_exp + required > exp)
        {
            return level;
        }
        total_exp += required;
    }
    return max_proficiency_level_;
}

uint32_t SkillProficiencyManager::GetRequiredExp(uint32_t proficiency_level)
{
    if (proficiency_level >= 1 && proficiency_level <= proficiency_table_.size())
    {
        return proficiency_table_[proficiency_level - 1].exp_required;
    }
    return 0;
}

uint32_t SkillProficiencyManager::GetMaxProficiencyLevel()
{
    return max_proficiency_level_;
}

bool SkillProficiencyManager::CanChallengeMastery(uint64_t steam_id, uint32_t skill_id)
{
    auto proficiency = GetProficiency(steam_id, skill_id);
    if (!proficiency) return false;
    return proficiency->proficiency_level >= max_proficiency_level_ && !proficiency->mastery_unlocked;
}

bool SkillProficiencyManager::UnlockMastery(uint64_t steam_id, uint32_t skill_id)
{
    auto proficiency = GetProficiency(steam_id, skill_id);
    if (!proficiency) return false;

    proficiency->mastery_unlocked = true;
    proficiency->last_update_time = GetCurrentTimestamp();
    return SaveProficiency(*proficiency);
}

bool SkillProficiencyManager::SaveProficiency(const PlayerProficiency& proficiency)
{    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO player_proficiency (steam_id, skill_id, proficiency_level, current_exp, mastery_unlocked, last_update_time) "
        << "VALUES (" << proficiency.steam_id << ", " << proficiency.skill_id << ", " << proficiency.proficiency_level << ", "
        << proficiency.current_exp << ", " << (proficiency.mastery_unlocked ? 1 : 0) << ", " << proficiency.last_update_time
        << ") ON DUPLICATE KEY UPDATE "
        << "proficiency_level=" << proficiency.proficiency_level << ", current_exp=" << proficiency.current_exp
        << ", mastery_unlocked=" << (proficiency.mastery_unlocked ? 1 : 0)
        << ", last_update_time=" << proficiency.last_update_time;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}
uint64_t SkillProficiencyManager::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
