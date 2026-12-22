#include "MySqlBreakthroughRepository.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <memory>
#include <string>

namespace
{
std::string Escape(DBConnection* conn, const std::string& value)
{
    return "'" + conn->EscapeString(value) + "'";
}

BreakthroughRecord ReadRecord(MYSQL_ROW row, uint64_t steam_id)
{
    BreakthroughRecord record;
    record.steam_id = steam_id;
    record.count = row[0] ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
    record.base_level = row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 1;
    record.last_target_level = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
    record.idempotency_key = row[3] ? row[3] : "";
    record.updated_at = row[4] ? std::stoull(row[4]) : 0;
    return record;
}
}

BreakthroughRecord MySqlBreakthroughRepository::Get(uint64_t steam_id)
{
    BreakthroughRecord record;
    record.steam_id = steam_id;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return record;
    }

    const std::string sql =
        "SELECT breakthrough_count, base_level, last_target_level, idempotency_key, updated_at "
        "FROM player_breakthrough WHERE steam_id = " +
        std::to_string(steam_id);
    if (!conn->Query(sql))
    {
        return record;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return record;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    if (row != nullptr)
    {
        record = ReadRecord(row, steam_id);
    }
    mysql_free_result(result);
    return record;
}

BreakthroughApplyResult MySqlBreakthroughRepository::Apply(const BreakthroughApply& request)
{
    BreakthroughApplyResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const std::string select_sql =
        "SELECT breakthrough_count, base_level, last_target_level, idempotency_key, updated_at "
        "FROM player_breakthrough WHERE steam_id = " +
        std::to_string(request.steam_id) + " FOR UPDATE";
    if (!conn->Query(select_sql))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    BreakthroughRecord record;
    record.steam_id = request.steam_id;
    bool exists = false;
    MYSQL_RES* select_result = conn->GetResult();
    if (select_result == nullptr)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_ROW row = mysql_fetch_row(select_result);
    if (row != nullptr)
    {
        record = ReadRecord(row, request.steam_id);
        exists = true;
    }
    mysql_free_result(select_result);

    if (!request.idempotency_key.empty() && record.idempotency_key == request.idempotency_key)
    {
        conn->Execute("COMMIT");
        result.record = record;
        result.replayed = true;
        return result;
    }
    if (record.count != request.expected_count)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::INVALID_REQUEST;
        result.record = record;
        return result;
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    const uint32_t new_count = record.count + 1;
    std::string write_sql;
    if (exists)
    {
        write_sql = "UPDATE player_breakthrough SET breakthrough_count = " +
                    std::to_string(new_count) + ", base_level = " +
                    std::to_string(request.new_level) + ", last_target_level = " +
                    std::to_string(request.new_level) + ", idempotency_key = " +
                    Escape(conn.get(), request.idempotency_key) + ", updated_at = " +
                    std::to_string(now) + " WHERE steam_id = " + std::to_string(request.steam_id);
    }
    else
    {
        write_sql =
            "INSERT INTO player_breakthrough (steam_id, breakthrough_count, base_level, "
            "last_target_level, idempotency_key, created_at, updated_at) VALUES (" +
            std::to_string(request.steam_id) + ", " + std::to_string(new_count) + ", " +
            std::to_string(request.new_level) + ", " + std::to_string(request.new_level) + ", " +
            Escape(conn.get(), request.idempotency_key) + ", " + std::to_string(now) + ", " +
            std::to_string(now) + ")";
    }

    if (!conn->Execute(write_sql) || !conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        LOG_ERROR("Breakthrough apply failed: steam_id={}, error={}", request.steam_id,
                  conn->GetErrorNo());
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    record.count = new_count;
    record.base_level = request.new_level;
    record.last_target_level = request.new_level;
    record.idempotency_key = request.idempotency_key;
    record.updated_at = now;
    result.record = record;
    return result;
}
