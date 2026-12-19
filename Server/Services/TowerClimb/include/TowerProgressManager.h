#pragma once

#include "TowerGenerator.h"
#include <cstdint>
#include <memory>
#include <unordered_map>

struct PlayerTowerProgress
{
    uint64_t steam_id = 0;
    uint32_t current_floor = 1;
    uint32_t highest_floor = 0;
    uint64_t total_play_time = 0;
    uint32_t total_defeats = 0;
    uint64_t last_save_time = 0;
    bool in_progress = false;
};

// 断点续爬的细粒度检查点（层 + 房间）。
// 表结构没有房间列，房间号放 Redis：tower:checkpoint:{steam_id}，TTL 7 天。
struct TowerCheckpoint
{
    uint32_t floor = 1;
    uint32_t room = 0;
    uint64_t update_time = 0;
};

class TowerProgressManager
{
public:
    static TowerProgressManager& Instance();

    bool Initialize();
    void Shutdown();

    // 首次访问自动建档（契约没有建号接口），默认 1 层、未进行中
    bool EnsureProgress(uint64_t steam_id);
    std::shared_ptr<PlayerTowerProgress> GetProgress(uint64_t steam_id);
    bool SaveProgress(const PlayerTowerProgress& progress);
    bool UpdateCurrentFloor(uint64_t steam_id, uint32_t floor);
    bool UpdateHighestFloor(uint64_t steam_id, uint32_t floor);

    bool CanResumeProgress(uint64_t steam_id);
    bool ClearProgress(uint64_t steam_id);

    // 层+房间粒度检查点：SaveProgress 进层时房间归 0，结算后指向下一层
    bool SaveCheckpoint(uint64_t steam_id, uint32_t floor, uint32_t room);
    std::shared_ptr<TowerCheckpoint> GetCheckpoint(uint64_t steam_id);
    bool ClearCheckpoint(uint64_t steam_id);

private:
    TowerProgressManager() = default;
    ~TowerProgressManager() = default;
    TowerProgressManager(const TowerProgressManager&) = delete;
    TowerProgressManager& operator=(const TowerProgressManager&) = delete;

    std::shared_ptr<PlayerTowerProgress> LoadFromDatabase(uint64_t steam_id);

    std::unordered_map<uint64_t, std::shared_ptr<PlayerTowerProgress>> progress_cache_;
};