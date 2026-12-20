#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

enum class ResonanceType
{
    None = 0,
    Basic = 1,      // 双标签一致
    Advanced = 2,   // 三技能特定组合
    Ultimate = 3    // 三标签一致
};

struct ResonanceEntry
{
    uint32_t id = 0;
    ResonanceType type = ResonanceType::None;
    std::vector<std::string> required_tags;
    std::vector<uint32_t> required_skill_ids;
    float bonus = 0.0f;
    std::string description;
};

// 战斗画像：标签/已装备技能来自 SkillSystem 的 RPC，本服务不直读对方表
struct ResonanceProfile
{
    std::vector<std::string> tags;
    std::vector<uint32_t> equipped_skill_ids;
    uint32_t min_skill_level = 0;
    uint32_t min_proficiency = 0;
};

struct EquippedResonance
{
    uint32_t resonance_id = 0;
    uint32_t slot_index = 0;
    uint32_t priority = 0;
};

struct PlayerResonanceRecord
{
    uint32_t resonance_id = 0;
    bool unlocked = false;
    uint64_t unlock_time = 0;
};

struct CodexRecord
{
    uint32_t codex_id = 0;
    uint32_t resonance_level = 0;
    bool unlocked = false;
    std::vector<std::string> tags;
    uint32_t season_id = 0;
    uint64_t unlock_time = 0;
};

// 技能共鸣：配置驱动（resonance.entries），玩家状态落 player_resonance / resonance_codex。
//
// 说明：
//   - 表结构没有装备槽位/优先级列（schema 是共享契约，不在本轮修改），
//     装备状态落 Redis：resonance:equipped:{steam_id}（JSON 数组，最多 max_slots 组）；
//   - 常驻增益先提供接口并落 Redis（resonance:buff:{steam_id}），
//     等角色属性表接入后由 CharacterGrowth 消费。
class ResonanceManager
{
public:
    static ResonanceManager& Instance();

    bool Initialize();
    void Shutdown();

    std::vector<std::shared_ptr<ResonanceEntry>> GetAllEntries() const;
    std::shared_ptr<ResonanceEntry> GetEntry(uint32_t resonance_id) const;

    // 匹配规则：双标签一致=基础；三技能特定组合=进阶；三标签一致=终极
    bool Matches(const ResonanceEntry& entry, const ResonanceProfile& profile) const;
    ResonanceType HighestMatch(const ResonanceProfile& profile) const;

    std::vector<PlayerResonanceRecord> GetPlayerResonances(uint64_t steam_id);
    bool IsUnlocked(uint64_t steam_id, uint32_t resonance_id);
    bool UnlockResonance(uint64_t steam_id, uint32_t resonance_id, uint32_t season_id);

    std::vector<CodexRecord> GetCodex(uint64_t steam_id);

    std::vector<EquippedResonance> GetEquipped(uint64_t steam_id);
    bool SaveEquipped(uint64_t steam_id, const std::vector<EquippedResonance>& equipped);

    // 常驻增益：已装备且当前仍满足条件的共鸣求和 + 技能等级/熟练度加成
    float CalculatePermanentBonus(const ResonanceProfile& profile,
                                  const std::vector<EquippedResonance>& equipped) const;
    bool RefreshPermanentBuff(uint64_t steam_id, float bonus);

    uint32_t MaxSlots() const { return max_slots_; }

private:
    ResonanceManager() = default;
    ~ResonanceManager() = default;
    ResonanceManager(const ResonanceManager&) = delete;
    ResonanceManager& operator=(const ResonanceManager&) = delete;

    void LoadFromConfig();
    void LoadDefaults();

    std::map<uint32_t, std::shared_ptr<ResonanceEntry>> entries_;
    uint32_t max_slots_ = 3;
    float level_bonus_per_level_ = 0.01f;
    float proficiency_bonus_per_level_ = 0.005f;
};
