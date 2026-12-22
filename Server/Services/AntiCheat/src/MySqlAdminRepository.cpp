#include "MySqlAdminRepository.h"

#include "AdminTypes.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <mysql/mysql.h>

namespace
{
std::string Escape(DBConnection* conn, const std::string& value)
{
    return "'" + conn->EscapeString(value) + "'";
}

bool QuerySingleRow(DBConnection* conn, const std::string& sql, MYSQL_ROW* row, MYSQL_RES** result)
{
    if (!conn->Query(sql))
    {
        return false;
    }
    *result = conn->GetResult();
    if (*result == nullptr)
    {
        return false;
    }
    *row = mysql_fetch_row(*result);
    return *row != nullptr;
}
}

std::optional<IAdminRepository::IdempotencyRecord> MySqlAdminRepository::FindIdempotency(
    const std::string& service_account, const std::string& key)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return std::nullopt;
    }

    const std::string sql =
        "SELECT request_hash, response_blob FROM admin_idempotency WHERE service_account = " +
        Escape(conn.get(), service_account) + " AND idempotency_key = " + Escape(conn.get(), key);
    MYSQL_ROW row = nullptr;
    MYSQL_RES* result = nullptr;
    if (!QuerySingleRow(conn.get(), sql, &row, &result))
    {
        if (result != nullptr)
        {
            mysql_free_result(result);
        }
        return std::nullopt;
    }
    IdempotencyRecord record;
    record.request_hash = row[0] ? row[0] : "";
    record.response_blob = row[1] ? row[1] : "";
    mysql_free_result(result);
    return record;
}

void MySqlAdminRepository::SaveIdempotency(const std::string& service_account,
                                           const std::string& key, const std::string& rpc_name,
                                           const std::string& request_hash,
                                           const std::string& response_blob, uint64_t created_at,
                                           uint64_t expires_at)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return;
    }
    // 并发下同 key 先到者胜出：IGNORE 保证后到者不覆盖首次结果
    const std::string sql =
        "INSERT IGNORE INTO admin_idempotency (service_account, idempotency_key, rpc_name, "
        "request_hash, response_blob, created_at, expires_at) VALUES (" +
        Escape(conn.get(), service_account) + ", " + Escape(conn.get(), key) + ", " +
        Escape(conn.get(), rpc_name) + ", " + Escape(conn.get(), request_hash) + ", " +
        Escape(conn.get(), response_blob) + ", " + std::to_string(created_at) + ", " +
        std::to_string(expires_at) + ")";
    if (!conn->Execute(sql))
    {
        LOG_ERROR("SaveIdempotency failed: account={}, key={}, error={}", service_account, key,
                  conn->GetErrorNo());
    }
}

bool MySqlAdminRepository::HasActivePunishment(uint64_t steam_id, uint32_t punishment_type,
                                               uint64_t now)
{
    if (punishment_type == ADMIN_PUNISHMENT_WARNING)
    {
        return false;  // 警告只留档，不构成叠加冲突
    }

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    if (punishment_type == ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN)
    {
        const std::string sql =
            "SELECT restriction_id FROM matchmaking_restriction WHERE steam_id = " +
            std::to_string(steam_id) + " AND active = 1 AND end_at > " + std::to_string(now) +
            " LIMIT 1";
        MYSQL_ROW row = nullptr;
        MYSQL_RES* result = nullptr;
        if (!QuerySingleRow(conn.get(), sql, &row, &result))
        {
            if (result != nullptr)
            {
                mysql_free_result(result);
            }
            return false;
        }
        mysql_free_result(result);
        return true;
    }

    if (punishment_type == ADMIN_PUNISHMENT_ACCOUNT_BAN)
    {
        const std::string sql =
            "SELECT banned, ban_time FROM player_anti_cheat_status WHERE steam_id = " +
            std::to_string(steam_id);
        MYSQL_ROW row = nullptr;
        MYSQL_RES* result = nullptr;
        if (!QuerySingleRow(conn.get(), sql, &row, &result))
        {
            if (result != nullptr)
            {
                mysql_free_result(result);
            }
            return false;
        }
        const bool banned = row[0] != nullptr && std::string(row[0]) == "1";
        const uint64_t ban_time = row[1] != nullptr ? std::stoull(row[1]) : 0;
        mysql_free_result(result);
        return banned && (ban_time == 0 || ban_time > now);
    }

    return false;
}

bool MySqlAdminRepository::IsKnownTarget(uint64_t steam_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }
    const std::string sql =
        "SELECT steam_id FROM player_anti_cheat_status WHERE steam_id = " + std::to_string(steam_id);
    MYSQL_ROW row = nullptr;
    MYSQL_RES* result = nullptr;
    if (!QuerySingleRow(conn.get(), sql, &row, &result))
    {
        if (result != nullptr)
        {
            mysql_free_result(result);
        }
        return false;
    }
    mysql_free_result(result);
    return true;
}

bool MySqlAdminRepository::SavePunishment(const PunishmentRecord& record)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    std::string sql;
    switch (record.punishment_type)
    {
        case ADMIN_PUNISHMENT_WARNING:
            // 警告：违规记录留档（confirmed=1）
            sql = "INSERT INTO violation_records (steam_id, violation_type, severity, evidence, "
                  "report_time, confirmed, confirm_time) VALUES (" +
                  std::to_string(record.steam_id) + ", 0, 1, " + Escape(conn.get(), record.reason) +
                  ", " + std::to_string(record.start_at) + ", 1, " +
                  std::to_string(record.start_at) + ")";
            break;
        case ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN:
            // 临时匹配冷却：8003 只读执行
            sql = "INSERT INTO matchmaking_restriction (restriction_id, steam_id, reason_code, "
                  "start_at, end_at, matchmaking_banned, active) VALUES (" +
                  Escape(conn.get(), "pun-" + std::to_string(record.punishment_id)) + ", " +
                  std::to_string(record.steam_id) + ", " +
                  std::to_string(record.punishment_type) + ", " +
                  std::to_string(record.start_at) + ", " + std::to_string(record.expires_at) +
                  ", 1, 1)";
            break;
        case ADMIN_PUNISHMENT_ACCOUNT_BAN:
            // 封禁：expires_at=0 表示永久
            sql = "INSERT INTO player_anti_cheat_status (steam_id, banned, ban_time, ban_reason) "
                  "VALUES (" +
                  std::to_string(record.steam_id) + ", 1, " + std::to_string(record.expires_at) +
                  ", " + Escape(conn.get(), record.reason) +
                  ") ON DUPLICATE KEY UPDATE banned = 1, ban_time = VALUES(ban_time), "
                  "ban_reason = VALUES(ban_reason)";
            break;
        default:
            return false;
    }

    if (!conn->Execute(sql))
    {
        LOG_ERROR("SavePunishment failed: steam_id={}, type={}, error={}, detail={}",
                  record.steam_id, record.punishment_type, conn->GetErrorNo(), sql);
        return false;
    }
    return true;
}

void MySqlAdminRepository::RevokePunishments(uint64_t steam_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return;
    }
    conn->Execute("UPDATE player_anti_cheat_status SET banned = 0 WHERE steam_id = " +
                  std::to_string(steam_id));
    conn->Execute("UPDATE matchmaking_restriction SET active = 0 WHERE steam_id = " +
                  std::to_string(steam_id) + " AND active = 1");
}
