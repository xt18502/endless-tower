#include "SeasonManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include <chrono>
#include <sstream>

SeasonManager& SeasonManager::Instance()
{
    static SeasonManager instance;
    return instance;
}

bool SeasonManager::Initialize()
{
    current_season_ = std::make_shared<SeasonInfo>();
    current_season_->season_id = 1;
    current_season_->season_name = "Season 1: The Beginning";
    current_season_->start_time = GetCurrentTimestamp();
    current_season_->end_time = current_season_->start_time + (90ULL * 24 * 60 * 60);
    current_season_->is_active = true;

    LOG_INFO("SeasonManager initialized: Season {} - {}", current_season_->season_name, current_season_->season_id);
    return true;
}

void SeasonManager::Shutdown()
{
    current_season_.reset();
    LOG_INFO("SeasonManager shutdown");
}

std::shared_ptr<SeasonInfo> SeasonManager::GetCurrentSeason()
{
    return current_season_;
}

bool SeasonManager::IsSeasonActive(uint32_t season_id)
{
    if (!current_season_) return false;
    uint64_t now = GetCurrentTimestamp();
    return current_season_->season_id == season_id &&
           current_season_->is_active &&
           now >= current_season_->start_time &&
           now <= current_season_->end_time;
}

std::vector<std::shared_ptr<SeasonTask>> SeasonManager::GetSeasonTasks(uint64_t steam_id, uint32_t season_id)
{
    std::vector<std::shared_ptr<SeasonTask>> result;

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return result;

    std::ostringstream sql;
    sql << "SELECT task_id, season_id, task_name, task_type, target_value, progress, completed, reward_id "
        << "FROM season_tasks WHERE steam_id = " << steam_id << " AND season_id = " << season_id;

    if (db->Query(sql.str()))
    {
        while (db->NextRow())
        {
            MYSQL_ROW row = mysql_fetch_row(db->GetResult());
            auto task = std::make_shared<SeasonTask>();
            task->task_id = std::stoul(row[0]);
            task->season_id = std::stoul(row[1]);
            task->task_name = row[2];
            task->task_type = std::stoul(row[3]);
            task->target_value = std::stoul(row[4]);
            task->progress = std::stoul(row[5]);
            task->completed = std::stoi(row[6]) == 1;
            task->reward_id = std::stoul(row[7]);
            result.push_back(task);
        }
        db->FreeResult();
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return result;
}

bool SeasonManager::UpdateTaskProgress(uint64_t steam_id, uint32_t task_id, uint32_t progress)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "UPDATE season_tasks SET progress = " << progress
        << " WHERE steam_id = " << steam_id << " AND task_id = " << task_id;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool SeasonManager::CompleteTask(uint64_t steam_id, uint32_t task_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "UPDATE season_tasks SET completed = 1 WHERE steam_id = " << steam_id << " AND task_id = " << task_id;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool SeasonManager::ResetSeasonData(uint32_t season_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "DELETE FROM season_tasks WHERE season_id = " << season_id;

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}
uint64_t SeasonManager::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
