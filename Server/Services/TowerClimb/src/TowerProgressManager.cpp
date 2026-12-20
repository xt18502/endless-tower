#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/TimeUtil.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/RedisPool.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <sstream>

namespace
{
    constexpr uint32_t kCheckpointTtlSeconds = 7 * 24 * 3600;

    std::string CheckpointKey(uint64_t steam_id)
    {
        return "tower:checkpoint:" + std::to_string(steam_id);
    }
} // namespace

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

bool TowerProgressManager::EnsureProgress(uint64_t steam_id)
{
    if (progress_cache_.find(steam_id) != progress_cache_.end())
    {
        return true;
    }

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    // 契约没有建号接口：首次访问自动建档，默认停在第 1 层
    std::ostringstream insert;
    insert << "INSERT IGNORE INTO player_tower_progress (steam_id, current_floor, highest_floor,"
           << " total_play_time, total_defeats, last_save_time, in_progress) VALUES ("
           << steam_id << ", 1, 0, 0, 0, " << GetCurrentTimestamp() << ", 0)";
    const bool inserted = db->Execute(insert.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    if (!inserted)
    {
        return false;
    }

    auto progress = LoadFromDatabase(steam_id);
    if (!progress)
    {
        return false;
    }
    progress_cache_[steam_id] = progress;
    return true;
}

std::shared_ptr<PlayerTowerProgress> TowerProgressManager::GetProgress(uint64_t steam_id)
{
    auto it = progress_cache_.find(steam_id);
    if (it != progress_cache_.end())
    {
        return it->second;
    }

    if (!EnsureProgress(steam_id))
    {
        return nullptr;
    }

    it = progress_cache_.find(steam_id);
    return it != progress_cache_.end() ? it->second : nullptr;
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

    const bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (success)
    {
        // 写后刷新进程内缓存，避免读到旧的 shared_ptr 内容
        progress_cache_[progress.steam_id] = std::make_shared<PlayerTowerProgress>(progress);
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

bool TowerProgressManager::SaveCheckpoint(uint64_t steam_id, uint32_t floor, uint32_t room)
{
    if (!RedisPool::Instance().IsInitialized())
    {
        LOG_WARN("Redis 不可用，层+房间检查点将不会持久化: steam_id={}", steam_id);
        return false;
    }

    nlohmann::json record;
    record["floor"] = floor;
    record["room"] = room;
    record["update_time"] = GetCurrentTimestamp();
    try
    {
        return RedisPool::Instance().Set(CheckpointKey(steam_id), record.dump(),
                                         std::chrono::seconds(kCheckpointTtlSeconds));
    }
    catch (const std::exception& e)
    {
        LOG_WARN("写入爬塔检查点失败: {}", e.what());
        return false;
    }
}

std::shared_ptr<TowerCheckpoint> TowerProgressManager::GetCheckpoint(uint64_t steam_id)
{
    if (!RedisPool::Instance().IsInitialized())
    {
        return nullptr;
    }

    try
    {
        auto raw = RedisPool::Instance().Get(CheckpointKey(steam_id));
        if (!raw.has_value())
        {
            return nullptr;
        }
        const auto record = nlohmann::json::parse(*raw);
        auto checkpoint = std::make_shared<TowerCheckpoint>();
        checkpoint->floor = record.value("floor", 1u);
        checkpoint->room = record.value("room", 0u);
        checkpoint->update_time = record.value("update_time", static_cast<uint64_t>(0));
        return checkpoint;
    }
    catch (const std::exception& e)
    {
        LOG_WARN("读取爬塔检查点失败: {}", e.what());
        return nullptr;
    }
}

bool TowerProgressManager::ClearCheckpoint(uint64_t steam_id)
{
    if (!RedisPool::Instance().IsInitialized())
    {
        return false;
    }
    try
    {
        return RedisPool::Instance().Del(CheckpointKey(steam_id));
    }
    catch (const std::exception& e)
    {
        LOG_WARN("清除爬塔检查点失败: {}", e.what());
        return false;
    }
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
        MYSQL_ROW row = db->GetRow();
        if (row != nullptr)
        {
            progress->steam_id = std::stoull(row[0]);
            progress->current_floor = std::stoul(row[1]);
            progress->highest_floor = std::stoul(row[2]);
            progress->total_play_time = std::stoull(row[3]);
            progress->total_defeats = std::stoul(row[4]);
            progress->last_save_time = std::stoull(row[5]);
            progress->in_progress = std::stoi(row[6] ? row[6] : "0") == 1;

            db->FreeResult();
            DatabasePool::Instance().ReturnConnection(std::move(db));
            return progress;
        }
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return nullptr;
}
