#include "SeasonManager.h"

#include "ConfigManager.h"
#include "DatabasePool.h"
#include "Logger.h"
#include "RedisPool.h"
#include "TimeUtil.h"

#include <sstream>

namespace
{
    constexpr const char* kCurrentSeasonKey = "season:current_id";

    std::string StateKey(uint32_t season_id)
    {
        return "season:state:" + std::to_string(season_id);
    }

    uint32_t ParseUint(const std::string& text, uint32_t fallback = 0)
    {
        try
        {
            return static_cast<uint32_t>(std::stoul(text));
        }
        catch (const std::exception&)
        {
            return fallback;
        }
    }
} // namespace

SeasonManager& SeasonManager::Instance()
{
    static SeasonManager instance;
    return instance;
}

void SeasonManager::EnsureLoaded()
{
    if (loaded_) return;
    loaded_ = true;

    auto& config = ConfigManager::Instance();
    current_season_ = std::make_shared<SeasonInfo>();
    current_season_->season_id = config.GetUint32("season", "current_season_id", 1);
    current_season_->season_name = config.GetString("season", "season_name", "Season");
    current_season_->start_time = config.GetUint64("season", "start_time", 0);
    current_season_->end_time = config.GetUint64("season", "end_time", 0);
    current_season_->season_state = config.GetUint32("season", "state", 1);

    LOG_INFO("SeasonManager 已加载配置：season_id={} name={}", current_season_->season_id,
             current_season_->season_name);
}

bool SeasonManager::Initialize()
{
    EnsureLoaded();
    return true;
}

void SeasonManager::Shutdown()
{
    current_season_.reset();
    loaded_ = false;
    LOG_INFO("SeasonManager shutdown");
}

std::shared_ptr<SeasonInfo> SeasonManager::GetCurrentSeason()
{
    EnsureLoaded();
    if (!current_season_)
    {
        return nullptr;
    }

    // 当前赛季与状态以 Redis 为准（编排会推进赛季），配置只提供初始值
    auto season = std::make_shared<SeasonInfo>(*current_season_);
    season->season_id = GetCurrentSeasonId();
    season->season_state = GetSeasonState(season->season_id);
    season->is_active = season->season_state == 1;
    return season;
}

bool SeasonManager::IsSeasonActive(uint32_t season_id)
{
    return GetSeasonState(season_id) == 1;
}

uint32_t SeasonManager::GetCurrentSeasonId()
{
    EnsureLoaded();
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            auto value = RedisPool::Instance().Get(kCurrentSeasonKey);
            if (value.has_value())
            {
                return ParseUint(*value, current_season_ ? current_season_->season_id : 1);
            }
        }
        catch (const std::exception& e)
        {
            LOG_WARN("读取当前赛季失败: {}", e.what());
        }
    }
    return current_season_ ? current_season_->season_id : 1;
}

void SeasonManager::SetCurrentSeasonId(uint32_t season_id)
{
    EnsureLoaded();
    if (current_season_)
    {
        current_season_->season_id = season_id;
    }
    if (RedisPool::Instance().IsInitialized())
    {
        RedisPool::Instance().Set(kCurrentSeasonKey, std::to_string(season_id));
    }
}

uint32_t SeasonManager::GetSeasonState(uint32_t season_id)
{
    EnsureLoaded();
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            auto value = RedisPool::Instance().Get(StateKey(season_id));
            if (value.has_value())
            {
                return ParseUint(*value, 0);
            }
        }
        catch (const std::exception& e)
        {
            LOG_WARN("读取赛季状态失败: {}", e.what());
        }
    }
    // Redis 无记录时回落到配置里的初始状态（仅对配置中的当前赛季有效）
    if (current_season_ && current_season_->season_id == season_id)
    {
        return current_season_->season_state;
    }
    return 0;
}

void SeasonManager::SetSeasonState(uint32_t season_id, uint32_t state)
{
    EnsureLoaded();
    if (current_season_ && current_season_->season_id == season_id)
    {
        current_season_->season_state = state;
    }
    if (RedisPool::Instance().IsInitialized())
    {
        RedisPool::Instance().Set(StateKey(season_id), std::to_string(state));
    }
    LOG_INFO("赛季状态更新: season_id={} state={}", season_id, state);
}

std::vector<std::shared_ptr<SeasonTask>> SeasonManager::GetSeasonTasks(uint64_t steam_id, uint32_t season_id)
{
    std::vector<std::shared_ptr<SeasonTask>> result;

    DBConnectionPtr db = DatabasePool::Instance().GetConnection();
    if (!db) return result;

    std::ostringstream sql;
    sql << "SELECT task_id, season_id, task_name, task_type, target_value, progress, completed, reward_id "
        << "FROM season_tasks WHERE steam_id = " << steam_id << " AND season_id = " << season_id;

    if (db->Query(sql.str()))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = db->GetRow();
            if (!row) continue;
            auto task = std::make_shared<SeasonTask>();
            task->task_id = static_cast<uint32_t>(std::stoul(row[0] ? row[0] : "0"));
            task->season_id = static_cast<uint32_t>(std::stoul(row[1] ? row[1] : "0"));
            task->task_name = row[2] ? row[2] : "";
            task->task_type = static_cast<uint32_t>(std::stoul(row[3] ? row[3] : "0"));
            task->target_value = static_cast<uint32_t>(std::stoul(row[4] ? row[4] : "0"));
            task->progress = static_cast<uint32_t>(std::stoul(row[5] ? row[5] : "0"));
            task->completed = row[6] && std::stoi(row[6]) == 1;
            task->reward_id = static_cast<uint32_t>(std::stoul(row[7] ? row[7] : "0"));
            result.push_back(task);
        }
        db->FreeResult();
    }

    return result;
}

bool SeasonManager::UpdateTaskProgress(uint64_t steam_id, uint32_t task_id, uint32_t progress)
{
    DBConnectionPtr db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "UPDATE season_tasks SET progress = " << progress
        << " WHERE steam_id = " << steam_id << " AND task_id = " << task_id;

    return db->Execute(sql.str());
}

bool SeasonManager::CompleteTask(uint64_t steam_id, uint32_t task_id)
{
    DBConnectionPtr db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "UPDATE season_tasks SET completed = 1 WHERE steam_id = " << steam_id
        << " AND task_id = " << task_id;

    return db->Execute(sql.str());
}

bool SeasonManager::ResetSeasonData(uint32_t season_id)
{
    DBConnectionPtr db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "DELETE FROM season_tasks WHERE season_id = " << season_id;
    return db->Execute(sql.str());
}
