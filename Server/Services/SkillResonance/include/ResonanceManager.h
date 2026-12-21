#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

enum class ResonanceType
{
    None,
    Basic,
    Advanced,
    Ultimate
};

struct ResonanceEntry
{
    uint32_t id;
    ResonanceType type;
    std::vector<std::string> required_tags;
    float bonus_effect;
    std::string bonus_description;
};

struct PlayerResonanceRecord
{
    uint64_t steam_id;
    uint32_t resonance_id;
    bool unlocked;
    uint64_t unlock_time;
};

class ResonanceManager
{
public:
    static ResonanceManager& Instance();

    bool Initialize();
    void Shutdown();

    ResonanceType CheckResonance(const std::vector<std::string>& equipped_tags);
    float CalculateResonanceBonus(const std::vector<std::string>& equipped_tags, uint32_t skill_level);

    std::vector<std::shared_ptr<ResonanceEntry>> GetUnlockedResonances(uint64_t steam_id);
    bool UnlockResonance(uint64_t steam_id, uint32_t resonance_id);

private:
    ResonanceManager() = default;
    ~ResonanceManager() = default;
    ResonanceManager(const ResonanceManager&) = delete;
    ResonanceManager& operator=(const ResonanceManager&) = delete;

    void LoadResonanceData();
    uint64_t GetCurrentTimestamp();

    std::unordered_map<uint32_t, std::shared_ptr<ResonanceEntry>> resonance_entries_;
};