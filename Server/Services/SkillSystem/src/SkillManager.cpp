#include "SkillManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include <sstream>

SkillManager& SkillManager::Instance()
{
    static SkillManager instance;
    return instance;
}

bool SkillManager::Initialize()
{
    LoadSkillData();
    LOG_INFO("SkillManager initialized with {} skills", skills_.size());
    return true;
}

void SkillManager::Shutdown()
{
    skills_.clear();
    player_skills_.clear();
    LOG_INFO("SkillManager shutdown");
}

void SkillManager::LoadSkillData()
{
    auto skill = std::make_shared<SkillData>();
    skill->skill_id = 1;
    skill->skill_name = "Power Strike";
    skill->type = SkillType::Active;
    skill->rarity = SkillRarity::Common;
    skill->function_tag = "damage";
    skill->damage_tag = "physical";
    skill->base_level = 1;
    skill->max_level = 20;
    skill->base_effect = 100.0f;
    skill->effect_growth = 10.0f;
    skill->proficiency_limit = 10;
    skills_[1] = skill;

    auto skill2 = std::make_shared<SkillData>();
    skill2->skill_id = 2;
    skill2->skill_name = "Fireball";
    skill2->type = SkillType::Active;
    skill2->rarity = SkillRarity::Rare;
    skill2->function_tag = "damage";
    skill2->damage_tag = "magic";
    skill2->base_level = 1;
    skill2->max_level = 20;
    skill2->base_effect = 150.0f;
    skill2->effect_growth = 15.0f;
    skill2->proficiency_limit = 10;
    skills_[2] = skill2;

    auto skill3 = std::make_shared<SkillData>();
    skill3->skill_id = 3;
    skill3->skill_name = "Swift Blade";
    skill3->type = SkillType::Passive;
    skill3->rarity = SkillRarity::Epic;
    skill3->function_tag = "buff";
    skill3->damage_tag = "physical";
    skill3->base_level = 1;
    skill3->max_level = 10;
    skill3->base_effect = 5.0f;
    skill3->effect_growth = 0.5f;
    skill3->proficiency_limit = 10;
    skills_[3] = skill3;
}

std::shared_ptr<SkillData> SkillManager::GetSkillData(uint32_t skill_id)
{
    auto it = skills_.find(skill_id);
    if (it != skills_.end())
    {
        return it->second;
    }
    return nullptr;
}

std::vector<std::shared_ptr<SkillData>> SkillManager::GetAllSkills()
{
    std::vector<std::shared_ptr<SkillData>> result;
    for (const auto& pair : skills_)
    {
        result.push_back(pair.second);
    }
    return result;
}

std::vector<std::shared_ptr<SkillData>> SkillManager::GetSkillsByTag(const std::string& tag)
{
    std::vector<std::shared_ptr<SkillData>> result;
    for (const auto& pair : skills_)
    {
        if (pair.second->function_tag == tag || pair.second->damage_tag == tag)
        {
            result.push_back(pair.second);
        }
    }
    return result;
}

bool SkillManager::IsSkillAvailable(uint64_t steam_id, uint32_t skill_id)
{
    auto skill = GetSkillData(skill_id);
    if (!skill) return false;

    auto player_skill_list = GetPlayerSkills(steam_id);
    for (const auto& player_skill : player_skill_list)
    {
        if (player_skill->skill_id == skill_id)
        {
            return true;
        }
    }
    return false;
}

bool SkillManager::CanEquipSkill(uint64_t steam_id, uint32_t slot_index)
{
    if (slot_index >= 6) return false;
    return true;
}

std::vector<std::shared_ptr<PlayerSkill>> SkillManager::GetPlayerSkills(uint64_t steam_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    std::vector<std::shared_ptr<PlayerSkill>> result;

    if (!db) return result;

    std::ostringstream sql;
    sql << "SELECT steam_id, skill_id, level, proficiency, is_equipped, slot_index, unlock_time "
        << "FROM player_skills WHERE steam_id = " << steam_id;

    if (db->Query(sql.str()))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = mysql_fetch_row(db->GetResult());
            auto player_skill = std::make_shared<PlayerSkill>();
            player_skill->steam_id = std::stoull(row[0]);
            player_skill->skill_id = std::stoul(row[1]);
            player_skill->level = std::stoul(row[2]);
            player_skill->proficiency = std::stoul(row[3]);
            player_skill->is_equipped = std::stoi(row[4]) == 1;
            player_skill->slot_index = std::stoul(row[5]);
            player_skill->unlock_time = std::stoull(row[6]);
            result.push_back(player_skill);
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

bool SkillManager::SavePlayerSkill(const PlayerSkill& skill)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO player_skills (steam_id, skill_id, level, proficiency, is_equipped, slot_index, unlock_time) "
        << "VALUES (" << skill.steam_id << ", " << skill.skill_id << ", " << skill.level << ", "
        << skill.proficiency << ", " << (skill.is_equipped ? 1 : 0) << ", " << skill.slot_index
        << ", " << skill.unlock_time << ") ON DUPLICATE KEY UPDATE "
        << "level=" << skill.level << ", proficiency=" << skill.proficiency
        << ", is_equipped=" << (skill.is_equipped ? 1 : 0) << ", slot_index=" << skill.slot_index;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}