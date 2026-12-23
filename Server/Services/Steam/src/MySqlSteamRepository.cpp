#include "MySqlSteamRepository.h"

#include "../../../Common/include/DatabasePool.h"

#include <memory>
#include <sstream>
#include <string>

namespace
{
std::string Escape(DBConnection* conn, const std::string& value)
{
    return "'" + conn->EscapeString(value) + "'";
}
}

bool MySqlSteamRepository::SaveSession(const SteamSessionRecord& record)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    std::ostringstream sql;
    sql << "INSERT INTO steam_session (steam_id, token_hash, issued_at, expires_at, last_seen_at, "
           "revoked) VALUES ("
        << record.steam_id << ", " << Escape(db.get(), record.token_hash) << ", "
        << record.issued_at << ", " << record.expires_at << ", " << record.last_seen_at << ", 0) "
        << "ON DUPLICATE KEY UPDATE expires_at = VALUES(expires_at), "
           "last_seen_at = VALUES(last_seen_at), revoked = 0";

    const bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool MySqlSteamRepository::HasActiveSession(uint64_t steam_id, const std::string& token_hash,
                                            uint64_t now)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    std::ostringstream sql;
    sql << "SELECT 1 FROM steam_session WHERE steam_id = " << steam_id
        << " AND token_hash = " << Escape(db.get(), token_hash)
        << " AND revoked = 0 AND expires_at > " << now << " LIMIT 1";

    bool found = false;
    if (db->Query(sql.str()))
    {
        MYSQL_RES* result = db->GetResult();
        if (result != nullptr)
        {
            found = mysql_fetch_row(result) != nullptr;
            mysql_free_result(result);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(db));
    return found;
}

bool MySqlSteamRepository::SaveAchievement(uint64_t steam_id, const std::string& achievement_id,
                                           uint64_t unlock_time)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    // 幂等：已解锁的成就保留首次解锁时间
    std::ostringstream sql;
    sql << "INSERT INTO player_achievements (steam_id, achievement_id, unlocked, unlock_time) "
           "VALUES ("
        << steam_id << ", " << Escape(db.get(), achievement_id) << ", 1, " << unlock_time << ") "
        << "ON DUPLICATE KEY UPDATE "
           "unlock_time = IF(unlocked = 1, unlock_time, VALUES(unlock_time)), unlocked = 1";

    const bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool MySqlSteamRepository::SaveLeaderboard(uint64_t steam_id, const std::string& leaderboard_name,
                                           int32_t score, uint64_t update_time)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    std::ostringstream sql;
    sql << "INSERT INTO steam_leaderboards (steam_id, leaderboard_name, score, update_time) "
           "VALUES ("
        << steam_id << ", " << Escape(db.get(), leaderboard_name) << ", " << score << ", "
        << update_time << ") "
        << "ON DUPLICATE KEY UPDATE score = VALUES(score), update_time = VALUES(update_time)";

    const bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}

bool MySqlSteamRepository::SaveCloudSave(uint64_t steam_id, const std::string& save_data,
                                         uint64_t update_time)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db)
    {
        return false;
    }

    std::ostringstream sql;
    sql << "INSERT INTO player_cloud_saves (steam_id, save_data, update_time) VALUES ("
        << steam_id << ", " << Escape(db.get(), save_data) << ", " << update_time << ") "
        << "ON DUPLICATE KEY UPDATE save_data = VALUES(save_data), "
           "update_time = VALUES(update_time)";

    const bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return success;
}
