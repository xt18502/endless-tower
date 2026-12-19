#include "TowerGenerator.h"
#include "../../../Common/include/Logger.h"
#include <algorithm>
#include <set>
#include <random>

TowerGenerator& TowerGenerator::Instance()
{
    static TowerGenerator instance;
    return instance;
}

bool TowerGenerator::Initialize()
{
    LOG_INFO("TowerGenerator initialized");
    return true;
}

void TowerGenerator::Shutdown()
{
    LOG_INFO("TowerGenerator shutdown");
}

FloorLayout TowerGenerator::GenerateFloor(uint32_t floor_number, const std::vector<std::string>& player_tags,
                                          uint32_t pcg_version)
{
    FloorLayout layout;
    layout.floor_number = floor_number;
    layout.type = GetFloorType(floor_number);

    // 同一个 (floor, pcg_version) 必须生成同一套参数：
    // 客户端本地 PCG 用 floor_seed，服务端用同一 seed 计算摘要，才能对账
    std::mt19937 rng(FloorSeed(floor_number) ^ (pcg_version * 2246822519u));
    std::uniform_int_distribution<uint32_t> room_dist(3, 8);
    layout.room_count = room_dist(rng);

    uint32_t monster_budget = layout.type == FloorType::Boss ? 6 :
                              (layout.type == FloorType::Elite ? 8 : 5 + floor_number / 10);
    switch (layout.type)
    {
    case FloorType::Boss:
        layout.elite_count = 0;
        break;
    case FloorType::Elite:
        layout.elite_count = std::max<uint32_t>(1, monster_budget / 4);
        break;
    default:
        layout.elite_count = monster_budget / 5;
        break;
    }
    layout.boss_id = layout.type == FloorType::Boss ? 1000 + floor_number / 20 : 0;

    // 怪物池：去重后的候选怪物 ID，数量与预算解耦（客户端按 budget 从池中取）
    std::set<uint32_t> monster_pool;
    const uint32_t pool_target = std::max<uint32_t>(monster_budget, 4) + 2;
    while (monster_pool.size() < pool_target)
    {
        monster_pool.insert(1 + rng() % 100);
    }
    // 用技能标签做一次确定性偏移，保证“适配玩家流派”的池子仍可复现
    uint32_t tag_salt = 0;
    for (const auto& tag : player_tags)
    {
        for (char c : tag) tag_salt = tag_salt * 131 + static_cast<unsigned char>(c);
    }
    if (tag_salt != 0)
    {
        monster_pool.insert(1 + (tag_salt % 100));
    }
    layout.monster_ids.assign(monster_pool.begin(), monster_pool.end());

    std::set<uint32_t> item_pool;
    const uint32_t item_target = layout.type == FloorType::Boss ? 5 :
                                 (layout.type == FloorType::Elite ? 3 : 2);
    while (item_pool.size() < item_target)
    {
        item_pool.insert(1000 + rng() % 1000);
    }
    layout.item_ids.assign(item_pool.begin(), item_pool.end());

    layout.environment_id = 1 + floor_number % 5;
    layout.monster_budget = monster_budget;
    return layout;
}

FloorType TowerGenerator::GetFloorType(uint32_t floor_number)
{
    if (floor_number % GetBossInterval() == 0)
        return FloorType::Boss;
    if (floor_number % GetEliteInterval() == 0)
        return FloorType::Elite;
    return FloorType::Normal;
}

int32_t TowerGenerator::CalculateDifficultyDelta(uint32_t floor_number, uint32_t player_level)
{
    // (层数-等级) 每差 1 级折算 1%，上下限 ±15%
    const int32_t diff = static_cast<int32_t>(floor_number) - static_cast<int32_t>(player_level);
    return std::clamp(diff, -15, 15);
}

std::vector<uint32_t> TowerGenerator::GenerateMonsterList(uint32_t floor_number, uint32_t count)
{
    std::vector<uint32_t> monsters;
    std::mt19937 rng(FloorSeed(floor_number));
    std::uniform_int_distribution<uint32_t> monster_dist(1, 100);

    for (uint32_t i = 0; i < count; ++i)
    {
        monsters.push_back(monster_dist(rng));
    }

    return monsters;
}

std::vector<uint32_t> TowerGenerator::GenerateItemList(uint32_t floor_number, uint32_t count)
{
    std::vector<uint32_t> items;
    std::mt19937 rng(FloorSeed(floor_number) ^ 0x9E3779B9u);
    std::uniform_int_distribution<uint32_t> item_dist(1000, 2000);

    for (uint32_t i = 0; i < count; ++i)
    {
        items.push_back(item_dist(rng));
    }

    return items;
}