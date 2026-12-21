#pragma once

#include "TowerGenerator.h"
#include <cstdint>
#include <memory>
#include <unordered_map>

struct PlayerTowerProgress
{
    uint64_t steam_id;
    uint32_t current_floor;
    uint32_t highest_floor;
    uint64_t total_play_time;
    uint32_t total_defeats;
    uint64_t last_save_time;
    bool in_progress;
};

class TowerProgressManager
{
public:
    static TowerProgressManager& Instance();

    bool Initialize();
    void Shutdown();

    std::shared_ptr<PlayerTowerProgress> GetProgress(uint64_t steam_id);
    bool SaveProgress(const PlayerTowerProgress& progress);
    bool UpdateCurrentFloor(uint64_t steam_id, uint32_t floor);
    bool UpdateHighestFloor(uint64_t steam_id, uint32_t floor);

    bool CanResumeProgress(uint64_t steam_id);
    bool ClearProgress(uint64_t steam_id);

private:
    TowerProgressManager() = default;
    ~TowerProgressManager() = default;
    TowerProgressManager(const TowerProgressManager&) = delete;
    TowerProgressManager& operator=(const TowerProgressManager&) = delete;

    std::shared_ptr<PlayerTowerProgress> LoadFromDatabase(uint64_t steam_id);
    std::shared_ptr<PlayerTowerProgress> LoadFromCache(uint64_t steam_id);
    uint64_t GetCurrentTimestamp();

    std::unordered_map<uint64_t, std::shared_ptr<PlayerTowerProgress>> progress_cache_;
};