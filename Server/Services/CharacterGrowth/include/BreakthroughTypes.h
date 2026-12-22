#pragma once

#include <cstdint>
#include <string>

// 8001 突破：6 次，节点 60/70/80/90/100/110（升到当前上限才能突破），
// 材料消耗 2/3/2/3/2/3，必成。
// 等级上限规则（已定稿）：基础上限 60，第 n 次突破后上限 = 60 + 10n，封顶 120，6 次刚好用尽。
inline constexpr uint32_t BREAKTHROUGH_MAX_COUNT = 6;
inline constexpr uint32_t BREAKTHROUGH_BASE_LEVEL_CAP = 60;
inline constexpr uint32_t BREAKTHROUGH_MAX_LEVEL_CAP = 120;
inline constexpr uint32_t BREAKTHROUGH_LEVEL_STEP = 10;
inline constexpr uint32_t BREAKTHROUGH_NODES[BREAKTHROUGH_MAX_COUNT] = {60, 70, 80, 90, 100, 110};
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
    const uint32_t cap = BREAKTHROUGH_BASE_LEVEL_CAP + count * BREAKTHROUGH_LEVEL_STEP;
    return cap > BREAKTHROUGH_MAX_LEVEL_CAP ? BREAKTHROUGH_MAX_LEVEL_CAP : cap;
}
