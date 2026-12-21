#include "BehaviorAnalyzer.h"
#include "../../../Common/include/Logger.h"
#include <chrono>

BehaviorAnalyzer& BehaviorAnalyzer::Instance()
{
    static BehaviorAnalyzer instance;
    return instance;
}

bool BehaviorAnalyzer::Initialize()
{
    LOG_INFO("BehaviorAnalyzer initialized");
    return true;
}

void BehaviorAnalyzer::Shutdown()
{
    player_behavior_data_.clear();
    LOG_INFO("BehaviorAnalyzer shutdown");
}

bool BehaviorAnalyzer::AnalyzePlayerBehavior(uint64_t steam_id, const std::string& action_type, uint32_t value)
{
    RecordPlayerAction(steam_id, action_type, value);

    if (action_type == "floor_speed")
    {
        return IsSuspiciousSpeed(steam_id, value, value);
    }
    else if (action_type == "damage")
    {
        return IsSuspiciousDamage(steam_id, value, value / 2);
    }
    else if (action_type == "proficiency_gain")
    {
        return IsSuspiciousProficiencyGain(steam_id, value, value / 2);
    }

    return false;
}

bool BehaviorAnalyzer::IsSuspiciousSpeed(uint64_t steam_id, uint32_t floor_reached, uint64_t time_taken)
{
    if (floor_reached == 0) return false;

    uint64_t avg_time_per_floor = time_taken / floor_reached;
    uint64_t suspicious_threshold = 60;

    if (avg_time_per_floor < suspicious_threshold)
    {
        LOG_WARN("Suspicious speed detected: steam_id={}, floor={}, time={}",
                 steam_id, floor_reached, avg_time_per_floor);
        return true;
    }

    return false;
}

bool BehaviorAnalyzer::IsSuspiciousDamage(uint64_t steam_id, uint32_t damage_dealt, uint32_t expected_damage)
{
    if (expected_damage == 0) return false;

    float ratio = static_cast<float>(damage_dealt) / expected_damage;

    if (ratio > 10.0f)
    {
        LOG_WARN("Suspicious damage detected: steam_id={}, dealt={}, expected={}",
                 steam_id, damage_dealt, expected_damage);
        return true;
    }

    return false;
}

bool BehaviorAnalyzer::IsSuspiciousProficiencyGain(uint64_t steam_id, uint32_t proficiency_gain, uint32_t expected_gain)
{
    if (expected_gain == 0) return false;

    float ratio = static_cast<float>(proficiency_gain) / expected_gain;

    if (ratio > 5.0f)
    {
        LOG_WARN("Suspicious proficiency gain detected: steam_id={}, gain={}, expected={}",
                 steam_id, proficiency_gain, expected_gain);
        return true;
    }

    return false;
}

void BehaviorAnalyzer::RecordPlayerAction(uint64_t steam_id, const std::string& action_type, uint32_t value)
{
    auto it = player_behavior_data_.find(steam_id);
    if (it == player_behavior_data_.end())
    {
        PlayerBehaviorData data;
        data.steam_id = steam_id;
        data.floor_reached = 0;
        data.play_time = 0;
        data.actions_per_minute = 0;
        data.proficiency_gain_rate = 0;
        data.last_action_time = GetCurrentTimestamp();
        player_behavior_data_[steam_id] = data;
        it = player_behavior_data_.find(steam_id);
    }

    it->second.last_action_time = GetCurrentTimestamp();
}
uint64_t BehaviorAnalyzer::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
