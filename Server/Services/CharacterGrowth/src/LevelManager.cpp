#include "LevelManager.h"
#include "../../../Common/include/Logger.h"

LevelManager& LevelManager::Instance()
{
    static LevelManager instance;
    return instance;
}

bool LevelManager::Initialize()
{
    BuildExpTable();
    LOG_INFO("LevelManager initialized with {} level entries", exp_table_.size());
    return true;
}

void LevelManager::Shutdown()
{
    exp_table_.clear();
    LOG_INFO("LevelManager shutdown");
}

void LevelManager::BuildExpTable()
{
    exp_table_.clear();
    exp_table_.reserve(max_base_level_ + 1);

    uint64_t cumulative_exp = 0;
    for (uint32_t level = 1; level <= max_base_level_; ++level)
    {
        uint64_t level_exp = 100ull * level * level + 500ull * level;
        cumulative_exp += level_exp;

        LevelExpTable entry;
        entry.level = level;
        entry.required_exp = cumulative_exp;
        entry.available_points = 5;

        exp_table_.push_back(entry);
    }
}

uint64_t LevelManager::GetRequiredExp(uint32_t level)
{
    if (level > max_base_level_)
        level = max_base_level_;

    if (level < 1)
        level = 1;

    if (level <= exp_table_.size())
    {
        return exp_table_[level - 1].required_exp;
    }

    return 0;
}

uint32_t LevelManager::GetAvailablePoints(uint32_t level)
{
    if (level >= 1 && level <= exp_table_.size())
    {
        return exp_table_[level - 1].available_points;
    }
    return 0;
}

uint32_t LevelManager::CalculateLevelFromExp(uint64_t total_exp)
{
    for (int i = static_cast<int>(exp_table_.size()) - 1; i >= 0; --i)
    {
        if (total_exp >= exp_table_[i].required_exp)
        {
            return exp_table_[i].level;
        }
    }
    return 1;
}

bool LevelManager::CanLevelUp(uint32_t current_level, uint64_t current_exp, uint64_t add_exp)
{
    if (current_level >= max_base_level_)
        return false;

    uint64_t required_exp = GetRequiredExp(current_level + 1);
    return (current_exp + add_exp) >= required_exp;
}

uint32_t LevelManager::GetExpToNextLevel(uint32_t current_level, uint64_t current_exp)
{
    if (current_level >= max_base_level_)
        return 0;

    uint64_t required_exp = GetRequiredExp(current_level + 1);
    if (current_exp >= required_exp)
        return 0;

    return static_cast<uint32_t>(required_exp - current_exp);
}