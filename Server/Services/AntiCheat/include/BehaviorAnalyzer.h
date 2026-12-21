#pragma once

#include "AntiCheatManager.h"
#include <cstdint>
#include <unordered_map>

struct PlayerBehaviorData
{
    uint64_t steam_id;
    uint32_t floor_reached;
    uint32_t play_time;
    uint32_t actions_per_minute;
    uint32_t proficiency_gain_rate;
    uint64_t last_action_time;
};

class BehaviorAnalyzer
{
public:
    static BehaviorAnalyzer& Instance();

    bool Initialize();
    void Shutdown();

    bool AnalyzePlayerBehavior(uint64_t steam_id, const std::string& action_type, uint32_t value);

    bool IsSuspiciousSpeed(uint64_t steam_id, uint32_t floor_reached, uint64_t time_taken);
    bool IsSuspiciousDamage(uint64_t steam_id, uint32_t damage_dealt, uint32_t expected_damage);
    bool IsSuspiciousProficiencyGain(uint64_t steam_id, uint32_t proficiency_gain, uint32_t expected_gain);

    void RecordPlayerAction(uint64_t steam_id, const std::string& action_type, uint32_t value);

private:
    BehaviorAnalyzer() = default;
    ~BehaviorAnalyzer() = default;
    BehaviorAnalyzer(const BehaviorAnalyzer&) = delete;
    BehaviorAnalyzer& operator=(const BehaviorAnalyzer&) = delete;

    std::unordered_map<uint64_t, PlayerBehaviorData> player_behavior_data_;

    uint64_t GetCurrentTimestamp();
};