#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct ProficiencyData
{
    uint32_t skill_id;
    uint32_t proficiency_level;
    uint32_t exp_required;
    uint32_t unlock_floor;
};

struct PlayerProficiency
{
    uint64_t steam_id;
    uint32_t skill_id;
    uint32_t proficiency_level;
    uint32_t current_exp;
    bool mastery_unlocked;
    uint64_t last_update_time;
};

class SkillProficiencyManager
{
public:
    static SkillProficiencyManager& Instance();

    bool Initialize();
    void Shutdown();

    bool AddProficiencyExp(uint64_t steam_id, uint32_t skill_id, uint32_t exp);
    std::shared_ptr<PlayerProficiency> GetProficiency(uint64_t steam_id, uint32_t skill_id);

    uint32_t GetProficiencyLevel(uint32_t skill_id, uint32_t exp);
    uint32_t GetRequiredExp(uint32_t proficiency_level);
    uint32_t GetMaxProficiencyLevel();

    bool CanChallengeMastery(uint64_t steam_id, uint32_t skill_id);
    bool UnlockMastery(uint64_t steam_id, uint32_t skill_id);

private:
    SkillProficiencyManager() = default;
    ~SkillProficiencyManager() = default;
    SkillProficiencyManager(const SkillProficiencyManager&) = delete;
    SkillProficiencyManager& operator=(const SkillProficiencyManager&) = delete;

    bool SaveProficiency(const PlayerProficiency& proficiency);
    void BuildProficiencyTable();
    uint64_t GetCurrentTimestamp();

    std::vector<ProficiencyData> proficiency_table_;
    uint32_t max_proficiency_level_ = 10;
};