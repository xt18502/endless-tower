#include "LevelManager.h"
#include "../../../Common/include/Logger.h"

#include <algorithm>

LevelManager& LevelManager::Instance()
{
    static LevelManager instance;
    return instance;
}

bool LevelManager::Initialize()
{
    BuildExpTable();
    LOG_INFO("LevelManager initialized: max_level={} points_per_level={} total_points_at_max={}",
             max_base_level_, points_per_level_, GetTotalPointsForLevel(max_base_level_));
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
    exp_table_.reserve(max_base_level_);

    LevelExpTable first;
    first.level = 1;
    first.required_exp = 0;
    exp_table_.push_back(first);

    // 1 级升 2 级需要 100 经验，之后按等级区间乘以对应系数（整数定点：105/110/115 除以 100）
    uint64_t level_exp = 100;
    for (uint32_t level = 1; level < max_base_level_; ++level)
    {
        LevelExpTable entry;
        entry.level = level + 1;
        entry.required_exp = exp_table_.back().required_exp + level_exp;
        exp_table_.push_back(entry);

        uint64_t numerator = 105;
        if (level >= 80)
        {
            numerator = 115;
        }
        else if (level >= 50)
        {
            numerator = 110;
        }
        level_exp = level_exp * numerator / 100;
    }
}

uint64_t LevelManager::GetExpRequiredForLevel(uint32_t level) const
{
    if (exp_table_.empty())
    {
        return 0;
    }
    const uint32_t clamped = std::clamp<uint32_t>(level, 1, max_base_level_);
    return exp_table_[clamped - 1].required_exp;
}

uint32_t LevelManager::GetTotalPointsForLevel(uint32_t level) const
{
    const uint32_t clamped = std::clamp<uint32_t>(level, 1, max_base_level_);
    return (clamped - 1) * points_per_level_;
}

uint32_t LevelManager::CalculateLevelFromExp(uint64_t total_exp) const
{
    for (int i = static_cast<int>(exp_table_.size()) - 1; i >= 0; --i)
    {
        if (total_exp >= exp_table_[static_cast<size_t>(i)].required_exp)
        {
            return exp_table_[static_cast<size_t>(i)].level;
        }
    }
    return 1;
}

bool LevelManager::CanLevelUp(uint32_t current_level, uint64_t total_exp) const
{
    if (current_level >= max_base_level_)
    {
        return false;
    }
    return total_exp >= GetExpRequiredForLevel(current_level + 1);
}

uint32_t LevelManager::GetExpToNextLevel(uint32_t current_level, uint64_t current_exp) const
{
    if (current_level >= max_base_level_)
    {
        return 0;
    }

    const uint64_t required = GetExpRequiredForLevel(current_level + 1);
    if (current_exp >= required)
    {
        return 0;
    }
    return static_cast<uint32_t>(required - current_exp);
}
