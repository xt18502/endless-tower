#pragma once

#include <memory>

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

enum class SkillType
{
    Active,
    Passive
};

enum class SkillRarity
{
    Common,
    Rare,
    Epic,
    Legendary
};

struct SkillData
{
    uint32_t skill_id;
    std::string skill_name;
    SkillType type;
    SkillRarity rarity;
    std::string function_tag;
    std::string damage_tag;
    uint32_t base_level;
    uint32_t max_level;
    float base_effect;
    float effect_growth;
    uint32_t proficiency_limit;
    std::vector<uint32_t> required_tower_floors;
};

struct PlayerSkill
{
    uint64_t steam_id;
    uint32_t skill_id;
    uint32_t level;
    uint32_t proficiency;
    bool is_equipped;
    uint32_t slot_index;
    uint64_t unlock_time;
};

class SkillManager
{
public:
    static SkillManager& Instance();

    bool Initialize();
    void Shutdown();

    std::shared_ptr<SkillData> GetSkillData(uint32_t skill_id);
    std::vector<std::shared_ptr<SkillData>> GetAllSkills();
    std::vector<std::shared_ptr<SkillData>> GetSkillsByTag(const std::string& tag);

    bool IsSkillAvailable(uint64_t steam_id, uint32_t skill_id);
    bool CanEquipSkill(uint64_t steam_id, uint32_t slot_index);

    std::vector<std::shared_ptr<PlayerSkill>> GetPlayerSkills(uint64_t steam_id);
    bool SavePlayerSkill(const PlayerSkill& skill);

private:
    SkillManager() = default;
    ~SkillManager() = default;
    SkillManager(const SkillManager&) = delete;
    SkillManager& operator=(const SkillManager&) = delete;

    void LoadSkillData();

    std::unordered_map<uint32_t, std::shared_ptr<SkillData>> skills_;
    std::unordered_map<uint64_t, std::vector<std::shared_ptr<PlayerSkill>>> player_skills_;
};