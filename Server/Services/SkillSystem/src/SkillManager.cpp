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

    auto skill4 = std::make_shared<SkillData>();
    skill4->skill_id = 4;
    skill4->skill_name = "Storm Call";
    skill4->type = SkillType::Active;
    skill4->rarity = SkillRarity::Epic;
    skill4->function_tag = "damage";
    skill4->damage_tag = "magic";
    skill4->base_level = 1;
    skill4->max_level = 10;
    skill4->base_effect = 180.0f;
    skill4->effect_growth = 12.0f;
    skill4->proficiency_limit = 10;
    skills_[4] = skill4;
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
    (void)steam_id;
    return slot_index < MaxEquipSlots();
}

std::vector<std::shared_ptr<PlayerSkill>> SkillManager::GetPlayerSkills(uint64_t steam_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    std::vector<std::shared_ptr<PlayerSkill>> result;

    if (!db) return result;

    // proficiency 以 player_proficiency 为准（表里的 player_skills.proficiency 是冗余展示列），
    // 没有熟练度记录时回落到 player_skills 自身，保证老数据也能正常展示
    std::ostringstream sql;
    sql << "SELECT ps.steam_id, ps.skill_id, ps.level, "
        << "COALESCE(pp.proficiency_level, ps.proficiency), ps.is_equipped, ps.slot_index, ps.unlock_time "
        << "FROM player_skills ps LEFT JOIN player_proficiency pp "
        << "ON pp.steam_id = ps.steam_id AND pp.skill_id = ps.skill_id "
        << "WHERE ps.steam_id = " << steam_id << " ORDER BY ps.slot_index, ps.skill_id";

    if (db->Query(sql.str()))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = db->GetRow();
            if (!row) continue;
            auto player_skill = std::make_shared<PlayerSkill>();
            player_skill->steam_id = std::stoull(row[0]);
            player_skill->skill_id = std::stoul(row[1]);
            player_skill->level = std::stoul(row[2]);
            player_skill->proficiency = static_cast<uint32_t>(std::stoul(row[3] ? row[3] : "0"));
            player_skill->is_equipped = std::stoi(row[4] ? row[4] : "0") == 1;
            player_skill->slot_index = static_cast<uint32_t>(std::stoul(row[5] ? row[5] : "0"));
            player_skill->unlock_time = std::stoull(row[6] ? row[6] : "0");
            result.push_back(player_skill);
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

std::shared_ptr<PlayerSkill> SkillManager::GetPlayerSkill(uint64_t steam_id, uint32_t skill_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return nullptr;

    std::ostringstream sql;
    sql << "SELECT steam_id, skill_id, level, proficiency, is_equipped, slot_index, unlock_time "
        << "FROM player_skills WHERE steam_id = " << steam_id << " AND skill_id = " << skill_id;

    std::shared_ptr<PlayerSkill> result;
    if (db->Query(sql.str()) && db->NextRow())
    {
        MYSQL_ROW row = db->GetRow();
        if (row != nullptr)
        {
            result = std::make_shared<PlayerSkill>();
            result->steam_id = std::stoull(row[0]);
            result->skill_id = std::stoul(row[1]);
            result->level = std::stoul(row[2]);
            result->proficiency = static_cast<uint32_t>(std::stoul(row[3] ? row[3] : "0"));
            result->is_equipped = std::stoi(row[4] ? row[4] : "0") == 1;
            result->slot_index = static_cast<uint32_t>(std::stoul(row[5] ? row[5] : "0"));
            result->unlock_time = std::stoull(row[6] ? row[6] : "0");
        }
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

bool SkillManager::EquipSkill(uint64_t steam_id, uint32_t skill_id, uint32_t slot_index)
{
    if (slot_index >= MaxEquipSlots()) return false;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    if (!db->Execute("START TRANSACTION"))
    {
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return false;
    }

    // 先确认拥有该技能（不能用 affected rows 判断：重复装备同一槽位时 MySQL 返回 0 行变更）
    const std::string exists_sql =
        "SELECT 1 FROM player_skills WHERE steam_id=" + std::to_string(steam_id) +
        " AND skill_id=" + std::to_string(skill_id);
    bool owned = false;
    if (db->Query(exists_sql))
    {
        owned = db->NextRow();
    }
    db->FreeResult();
    if (!owned)
    {
        db->Execute("ROLLBACK");
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return false;
    }

    // 同一槽位只允许一个技能：先把占位技能卸下，再装备目标技能
    const std::string clear_slot =
        "UPDATE player_skills SET is_equipped=0, slot_index=0 WHERE steam_id=" + std::to_string(steam_id) +
        " AND is_equipped=1 AND slot_index=" + std::to_string(slot_index) +
        " AND skill_id<>" + std::to_string(skill_id);
    if (!db->Execute(clear_slot))
    {
        db->Execute("ROLLBACK");
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return false;
    }

    const std::string equip_sql =
        "UPDATE player_skills SET is_equipped=1, slot_index=" + std::to_string(slot_index) +
        " WHERE steam_id=" + std::to_string(steam_id) + " AND skill_id=" + std::to_string(skill_id);
    if (!db->Execute(equip_sql))
    {
        db->Execute("ROLLBACK");
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return false;
    }

    if (!db->Execute("COMMIT"))
    {
        db->Execute("ROLLBACK");
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return false;
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return true;
}

bool SkillManager::UnequipSkill(uint64_t steam_id, uint32_t skill_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    const std::string sql =
        "UPDATE player_skills SET is_equipped=0, slot_index=0 WHERE steam_id=" +
        std::to_string(steam_id) + " AND skill_id=" + std::to_string(skill_id) + " AND is_equipped=1";
    // 未装备时 affected=0，同样视为成功（幂等）
    const bool success = db->Execute(sql);
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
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