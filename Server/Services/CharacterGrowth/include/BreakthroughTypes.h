#pragma once

#include <cstdint>
#include <string>

// 8001 突破：6 次，节点 10/20/30/40/50/60，材料消耗 2/3/2/3/2/3，必成。
// 等级上限规则：Doc《角色成长模块（优化）》只写了“基础等级上限 100”，未明确每次突破的递增，
// 当前按“每次突破 +10、封顶 100”实现（6 次后上限 70，剩余 30 级无突破节点，待架构确认）。
inline constexpr uint32_t BREAKTHROUGH_MAX_COUNT = 6;
inline constexpr uint32_t BREAKTHROUGH_BASE_LEVEL_CAP = 100;
inline constexpr uint32_t BREAKTHROUGH_LEVEL_STEP = 10;
inline constexpr uint32_t BREAKTHROUGH_NODES[BREAKTHROUGH_MAX_COUNT] = {10, 20, 30, 40, 50, 60};
inline constexpr uint32_t BREAKTHROUGH_COSTS[BREAKTHROUGH_MAX_COUNT] = {2, 3, 2, 3, 2, 3};

struct BreakthroughRecord
{
    uint64_t steam_id = 0;
    uint32_t count = 0;
    uint32_t base_level = 1;
    uint32_t last_target_level = 0;
    std::string idempotency_key;
    uint64_t updated_at = 0;
};

struct BreakthroughApply
{
    uint64_t steam_id = 0;
    uint32_t expected_count = 0;
    uint32_t new_level = 0;
    std::string idempotency_key;
};

struct BreakthroughApplyResult
{
    int32_t error_code = 0;
    BreakthroughRecord record;
    bool replayed = false;
};

inline uint32_t BreakthroughLevelCap(uint32_t count)
{
    const uint32_t cap = (count + 1) * BREAKTHROUGH_LEVEL_STEP;
    return cap > BREAKTHROUGH_BASE_LEVEL_CAP ? BREAKTHROUGH_BASE_LEVEL_CAP : cap;
}
