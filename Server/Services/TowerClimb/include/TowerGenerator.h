#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <random>

enum class FloorType
{
    Normal,
    Elite,
    Boss
};

struct FloorLayout
{
    uint32_t floor_number;
    FloorType type;
    uint32_t room_count;
    std::vector<uint32_t> monster_ids;
    std::vector<uint32_t> item_ids;
    uint32_t difficulty;
    uint32_t recommended_power;
};

class TowerGenerator
{
public:
    static TowerGenerator& Instance();

    bool Initialize();
    void Shutdown();

    FloorLayout GenerateFloor(uint32_t floor_number, const std::vector<std::string>& player_tags);
    FloorType GetFloorType(uint32_t floor_number);

    uint32_t CalculateDifficulty(uint32_t floor_number);
    std::vector<uint32_t> GenerateMonsterList(uint32_t floor_number, uint32_t count);
    std::vector<uint32_t> GenerateItemList(uint32_t floor_number, uint32_t count);

private:
    TowerGenerator() = default;
    ~TowerGenerator() = default;
    TowerGenerator(const TowerGenerator&) = delete;
    TowerGenerator& operator=(const TowerGenerator&) = delete;

    uint32_t GetEliteInterval() const { return 10; }
    uint32_t GetBossInterval() const { return 20; }

    std::mt19937 rng_;
};