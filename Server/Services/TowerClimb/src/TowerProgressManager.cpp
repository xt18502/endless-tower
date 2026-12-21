#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/RedisPool.h"
#include <chrono>
#include <sstream>

TowerProgressManager& TowerProgressManager::Instance()
{
    static TowerProgressManager instance;
    return instance;
}

bool TowerProgressManager::Initialize()
{
    LOG_INFO("TowerProgressManager initialized");
    return true;
}

void TowerProgressManager::Shutdown()
{
    progress_cache_.clear();
    LOG_INFO("TowerProgressManager shutdown");
}

std::shared_ptr<PlayerTowerProgress> TowerProgressManager::GetProgress(uint64_t steam_id)
{
    auto it = progress_cache_.find(steam_id);
    if (it != progress_cache_.end())
    {
        return it->second;
    }

    auto progress = LoadFromCache(steam_id);
    if (!progress)
    {
        progress = LoadFromDatabase(steam_id);
    }

    if (progress)
    {
        progress_cache_[steam_id] = progress;
    }

    return progress;
}

bool TowerProgressManager::SaveProgress(const PlayerTowerProgress& progress)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO player_tower_progress (steam_id, current_floor, highest_floor, total_play_time, "
        << "total_defeats, last_save_time, in_progress) VALUES (" << progress.steam_id << ", "
        << progress.current_floor << ", " << progress.highest_floor << ", " << progress.total_play_time << ", "
        << progress.total_defeats << ", " << progress.last_save_time << ", " << (progress.in_progress ? 1 : 0)
        << ") ON DUPLICATE KEY UPDATE current_floor=" << progress.current_floor
        << ", highest_floor=" << progress.highest_floor << ", total_play_time=" << progress.total_play_time
        << ", total_defeats=" << progress.total_defeats << ", last_save_time=" << progress.last_save_time
        << ", in_progress=" << (progress.in_progress ? 1 : 0);

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (success)
    {
        RedisPool::Instance().Del("cache:tower_progress:" + std::to_string(progress.steam_id));
    }

    return success;
}

bool TowerProgressManager::UpdateCurrentFloor(uint64_t steam_id, uint32_t floor)
{
    auto progress = GetProgress(steam_id);
    if (!progress) return false;

    progress->current_floor = floor;
    progress->last_save_time = GetCurrentTimestamp();
    return SaveProgress(*progress);
}

bool TowerProgressManager::UpdateHighestFloor(uint64_t steam_id, uint32_t floor)
{
    auto progress = GetProgress(steam_id);
    if (!progress) return false;

    if (floor > progress->highest_floor)
    {
        progress->highest_floor = floor;
        progress->last_save_time = GetCurrentTimestamp();
        return SaveProgress(*progress);
    }
    return true;
}

bool TowerProgressManager::CanResumeProgress(uint64_t steam_id)
{
    auto progress = GetProgress(steam_id);
    if (!progress) return false;
    return progress->in_progress && progress->current_floor > 0;
}

bool TowerProgressManager::ClearProgress(uint64_t steam_id)
{
    auto progress = GetProgress(steam_id);
    if (!progress) return false;

    progress->current_floor = 1;
    progress->in_progress = false;
    progress->last_save_time = GetCurrentTimestamp();
    return SaveProgress(*progress);
}

std::shared_ptr<PlayerTowerProgress> TowerProgressManager::LoadFromDatabase(uint64_t steam_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return nullptr;

    std::ostringstream sql;
    sql << "SELECT steam_id, current_floor, highest_floor, total_play_time, total_defeats, "
        << "last_save_time, in_progress FROM player_tower_progress WHERE steam_id = " << steam_id;

    auto progress = std::make_shared<PlayerTowerProgress>();

    if (db->Query(sql.str()) && db->NextRow())
    {
        MYSQL_ROW row = mysql_fetch_row(db->GetResult());
        progress->steam_id = std::stoull(row[0]);
        progress->current_floor = std::stoul(row[1]);
        progress->highest_floor = std::stoul(row[2]);
        progress->total_play_time = std::stoull(row[3]);
        progress->total_defeats = std::stoul(row[4]);
        progress->last_save_time = std::stoull(row[5]);
        progress->in_progress = std::stoi(row[6]) == 1;

        db->FreeResult();
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return progress;
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return nullptr;
}

std::shared_ptr<PlayerTowerProgress> TowerProgressManager::LoadFromCache(uint64_t steam_id)
{
    auto cache_key = "cache:tower_progress:" + std::to_string(steam_id);
    auto cached = RedisPool::Instance().Get(cache_key);

    if (cached.has_value())
    {
        auto progress = std::make_shared<PlayerTowerProgress>();
        return progress;
    }

    return nullptr;
}
uint64_t TowerProgressManager::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
