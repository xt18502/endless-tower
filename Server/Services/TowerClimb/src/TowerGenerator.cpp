#include "TowerGenerator.h"
#include "../../../Common/include/Logger.h"
#include <random>

TowerGenerator& TowerGenerator::Instance()
{
    static TowerGenerator instance;
    return instance;
}

bool TowerGenerator::Initialize()
{
    std::random_device rd;
    rng_.seed(rd());
    LOG_INFO("TowerGenerator initialized");
    return true;
}

void TowerGenerator::Shutdown()
{
    LOG_INFO("TowerGenerator shutdown");
}

FloorLayout TowerGenerator::GenerateFloor(uint32_t floor_number, const std::vector<std::string>& player_tags)
{
    FloorLayout layout;
    layout.floor_number = floor_number;
    layout.type = GetFloorType(floor_number);
    layout.difficulty = CalculateDifficulty(floor_number);
    layout.recommended_power = layout.difficulty * 100;

    std::uniform_int_distribution<uint32_t> room_dist(3, 8);
    layout.room_count = room_dist(rng_);

    uint32_t monster_count = layout.type == FloorType::Boss ? 1 :
                            (layout.type == FloorType::Elite ? 3 : 5 + floor_number / 10);
    layout.monster_ids = GenerateMonsterList(floor_number, monster_count);

    uint32_t item_count = layout.type == FloorType::Boss ? 5 :
                         (layout.type == FloorType::Elite ? 3 : 2);
    layout.item_ids = GenerateItemList(floor_number, item_count);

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

uint32_t TowerGenerator::CalculateDifficulty(uint32_t floor_number)
{
    return floor_number / 10 + 1;
}

std::vector<uint32_t> TowerGenerator::GenerateMonsterList(uint32_t floor_number, uint32_t count)
{
    std::vector<uint32_t> monsters;
    std::uniform_int_distribution<uint32_t> monster_dist(1, 100);

    for (uint32_t i = 0; i < count; ++i)
    {
        monsters.push_back(monster_dist(rng_));
    }

    return monsters;
}

std::vector<uint32_t> TowerGenerator::GenerateItemList(uint32_t floor_number, uint32_t count)
{
    std::vector<uint32_t> items;
    std::uniform_int_distribution<uint32_t> item_dist(1000, 2000);

    for (uint32_t i = 0; i < count; ++i)
    {
        items.push_back(item_dist(rng_));
    }

    return items;
}