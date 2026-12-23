#include "MySqlSeasonRepository.h"

#include "../../../Common/include/DatabasePool.h"

#include <algorithm>
#include <memory>
#include <sstream>
#include <string>

namespace
{
constexpr uint32_t kMaxLeaderboardLimit = 500;

std::string Escape(DBConnection* conn, const std::string& value)
{
    return "'" + conn->EscapeString(value) + "'";
}

uint64_t ReadUint64(MYSQL_ROW row, unsigned int column)
{
    return row[column] != nullptr ? std::stoull(row[column]) : 0;
}

uint32_t ReadUint32(MYSQL_ROW row, unsigned int column)
{
    return row[column] != nullptr ? static_cast<uint32_t>(std::stoul(row[column])) : 0;
}
}

bool MySqlSeasonRepository::LoadTaskProgress(uint64_t steam_id, uint32_t season_id,
                                             std::vector<SeasonTaskProgressRecord>* out)
{
    if (out == nullptr)
    {
        return false;
    }
    out->clear();

    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    std::ostringstream sql;
    sql << "SELECT task_id, progress, completed FROM season_tasks WHERE steam_id = " << steam_id
        << " AND season_id = " << season_id;

    bool success = db->Query(sql.str());
    if (success)
    {
        MYSQL_RES* result = db->GetResult();
        if (result == nullptr)
        {
            success = false;
        }
        else
        {
            while (MYSQL_ROW row = mysql_fetch_row(result))
            {
                SeasonTaskProgressRecord record;
                record.task_id = ReadUint32(row, 0);
                record.progress = ReadUint32(row, 1);
                record.completed = ReadUint32(row, 2) != 0;
                out->push_back(record);
            }
            mysql_free_result(result);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool MySqlSeasonRepository::ClaimTask(uint64_t steam_id, uint32_t season_id,
                                      const SeasonTaskDefinition& task, uint64_t now)
{
    (void)now;  // schema.sql 的 season_tasks 没有完成时间列，不额外改共享契约

    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    // 按 task_id 幂等：已完成的行保留首次 progress/completed，重复领取不产生第二次结果
    std::ostringstream sql;
    sql << "INSERT INTO season_tasks (steam_id, season_id, task_id, task_name, task_type, "
           "target_value, progress, completed, reward_id) VALUES ("
        << steam_id << ", " << season_id << ", " << task.task_id << ", "
        << Escape(db.get(), task.task_name) << ", " << task.task_type << ", " << task.target_value
        << ", " << task.target_value << ", 1, 0) "
        << "ON DUPLICATE KEY UPDATE progress = IF(completed = 1, progress, VALUES(progress)), "
           "completed = 1";

    const bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool MySqlSeasonRepository::LoadLeaderboard(uint32_t season_id, uint32_t limit,
                                            std::vector<SeasonLeaderboardRecord>* out)
{
    if (out == nullptr)
    {
        return false;
    }
    out->clear();

    const uint32_t capped_limit = std::min(limit == 0 ? SEASON_LEADERBOARD_DEFAULT_LIMIT : limit,
                                           kMaxLeaderboardLimit);

    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    std::ostringstream sql;
    sql << "SELECT steam_id, player_name, floor_reached, ranked_seed, score, update_time "
        << "FROM season_leaderboard WHERE season_id = " << season_id
        << " ORDER BY floor_reached DESC, ranked_seed ASC, steam_id ASC LIMIT " << capped_limit;

    bool success = db->Query(sql.str());
    if (success)
    {
        MYSQL_RES* result = db->GetResult();
        if (result == nullptr)
        {
            success = false;
        }
        else
        {
            while (MYSQL_ROW row = mysql_fetch_row(result))
            {
                SeasonLeaderboardRecord record;
                record.season_id = season_id;
                record.steam_id = ReadUint64(row, 0);
                record.player_name = row[1] != nullptr ? row[1] : "";
                record.floor_reached = ReadUint32(row, 2);
                record.ranked_seed = ReadUint64(row, 3);
                record.score = ReadUint32(row, 4);
                record.update_time = ReadUint64(row, 5);
                out->push_back(std::move(record));
            }
            mysql_free_result(result);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}
