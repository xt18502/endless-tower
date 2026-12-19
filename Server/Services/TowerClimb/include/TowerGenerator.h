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
    uint32_t floor_number = 0;
    FloorType type = FloorType::Normal;
    uint32_t room_count = 0;
    std::vector<uint32_t> monster_ids;
    std::vector<uint32_t> item_ids;
    uint32_t monster_budget = 0;
    uint32_t elite_count = 0;
    uint32_t boss_id = 0;
    uint32_t environment_id = 0;
    uint32_t difficulty = 0;
    uint32_t recommended_power = 0;
};

class TowerGenerator
{
public:
    static TowerGenerator& Instance();

    bool Initialize();
    void Shutdown();

    // 确定性生成：同一个 (floor, pcg_version) 必须得到完全一致的参数，客户端才能校验摘要
    FloorLayout GenerateFloor(uint32_t floor_number, const std::vector<std::string>& player_tags,
                              uint32_t pcg_version);
    FloorType GetFloorType(uint32_t floor_number);

    // 难度偏移：clamp((层数-等级)*1%, -15%, +15%)，返回百分比整数
    static int32_t CalculateDifficultyDelta(uint32_t floor_number, uint32_t player_level);
    // 确定性种子，客户端与 ReportFloorLayout 用同一算法校验
    static uint32_t FloorSeed(uint32_t floor_number) { return floor_number * 2654435761u; }

    std::vector<uint32_t> GenerateMonsterList(uint32_t floor_number, uint32_t count);
    std::vector<uint32_t> GenerateItemList(uint32_t floor_number, uint32_t count);

private:
    TowerGenerator() = default;
    ~TowerGenerator() = default;
    TowerGenerator(const TowerGenerator&) = delete;
    TowerGenerator& operator=(const TowerGenerator&) = delete;

    uint32_t GetEliteInterval() const { return 10; }
    uint32_t GetBossInterval() const { return 20; }
};