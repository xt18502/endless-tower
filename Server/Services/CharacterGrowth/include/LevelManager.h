#pragma once

#include <cstdint>
#include <vector>

struct LevelExpTable
{
    uint32_t level;
    uint64_t required_exp;
    uint32_t available_points;
};

class LevelManager
{
public:
    static LevelManager& Instance();

    bool Initialize();
    void Shutdown();

    uint64_t GetRequiredExp(uint32_t level);
    uint32_t GetAvailablePoints(uint32_t level);
    uint32_t CalculateLevelFromExp(uint64_t total_exp);
    bool CanLevelUp(uint32_t current_level, uint64_t current_exp, uint64_t add_exp);

    uint32_t GetMaxBaseLevel() const { return max_base_level_; }
    uint32_t GetExpToNextLevel(uint32_t current_level, uint64_t current_exp);

private:
    LevelManager() = default;
    ~LevelManager() = default;
    LevelManager(const LevelManager&) = delete;
    LevelManager& operator=(const LevelManager&) = delete;

    void BuildExpTable();

    std::vector<LevelExpTable> exp_table_;
    uint32_t max_base_level_ = 100;
};