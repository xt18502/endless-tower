#include "MySqlCosmeticRepository.h"

#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

#include <mysql/mysql.h>

#include <string>
#include <vector>

namespace
{
// MySQL 错误码 1062：唯一键冲突（幂等键重复）
constexpr uint32_t kDuplicateEntry = 1062;

std::string Quote(DBConnection& conn, const std::string& value)
{
    return "'" + conn.EscapeString(value) + "'";
}

// 非退款动作的 external_ref 落 NULL：唯一键 (steam_id, external_ref) 允许多个 NULL
std::string NullableQuote(DBConnection& conn, const std::string& value)
{
    return value.empty() ? std::string("NULL") : Quote(conn, value);
}

std::string RowString(MYSQL_ROW row, unsigned int index)
{
    return (row != nullptr && row[index] != nullptr) ? std::string(row[index]) : std::string();
}

uint64_t RowU64(MYSQL_ROW row, unsigned int index)
{
    return (row != nullptr && row[index] != nullptr) ? std::stoull(row[index]) : 0;
}

int32_t RowI32(MYSQL_ROW row, unsigned int index)
{
    return (row != nullptr && row[index] != nullptr) ? std::stoi(row[index]) : 0;
}

constexpr const char* kInventoryColumns =
    "grant_id, cosmetic_id, steam_item_id, state, acquired_at, updated_at, last_synced_at, "
    "backfill_attempts, last_backfill_at, last_backfill_error";

CosmeticInventoryRecord ReadInventory(MYSQL_ROW row, unsigned int offset = 0)
{
    CosmeticInventoryRecord record;
    record.grant_id = RowString(row, offset + 0);
    record.cosmetic_id = RowString(row, offset + 1);
    record.steam_item_id = RowU64(row, offset + 2);
    record.state = RowI32(row, offset + 3);
    record.acquired_at = RowU64(row, offset + 4);
    record.updated_at = RowU64(row, offset + 5);
    record.last_synced_at = RowU64(row, offset + 6);
    record.backfill_attempts = static_cast<uint32_t>(RowU64(row, offset + 7));
    record.last_backfill_at = RowU64(row, offset + 8);
    record.last_backfill_error = RowString(row, offset + 9);
    return record;
}

std::string ActionValues(DBConnection& conn, const CosmeticActionRecord& action)
{
    return "(" + Quote(conn, action.idempotency_key) + ", " + Quote(conn, action.action) + ", " +
           Quote(conn, action.grant_id) + ", " + std::to_string(action.steam_id) + ", " +
           Quote(conn, action.cosmetic_id) + ", " + Quote(conn, action.run_id) + ", " +
           Quote(conn, action.drop_uid) + ", " + std::to_string(action.steam_item_id) + ", " +
           std::to_string(action.state) + ", " + Quote(conn, action.reason) + ", " +
           NullableQuote(conn, action.external_ref) + ", " +
           std::to_string(action.created_at) + ")";
}

constexpr const char* kActionColumns =
    "idempotency_key, action, grant_id, steam_id, cosmetic_id, run_id, drop_uid, steam_item_id, "
    "state, reason, external_ref, created_at";

constexpr const char* kActionInsert =
    "INSERT INTO cosmetic_grant (idempotency_key, action, grant_id, steam_id, cosmetic_id, run_id, "
    "drop_uid, steam_item_id, state, reason, external_ref, created_at) VALUES ";

CosmeticActionRecord ReadAction(MYSQL_ROW row)
{
    CosmeticActionRecord record;
    record.idempotency_key = RowString(row, 0);
    record.action = RowString(row, 1);
    record.grant_id = RowString(row, 2);
    record.steam_id = RowU64(row, 3);
    record.cosmetic_id = RowString(row, 4);
    record.run_id = RowString(row, 5);
    record.drop_uid = RowString(row, 6);
    record.steam_item_id = RowU64(row, 7);
    record.state = RowI32(row, 8);
    record.reason = RowString(row, 9);
    record.external_ref = RowString(row, 10);
    record.created_at = RowU64(row, 11);
    return record;
}
}

std::optional<CosmeticActionRecord> MySqlCosmeticRepository::FindAction(
    const std::string& idempotency_key)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return std::nullopt;
    }

    const std::string sql = std::string("SELECT ") + kActionColumns +
                            " FROM cosmetic_grant WHERE idempotency_key = " +
                            Quote(*conn, idempotency_key) + " LIMIT 1";
    if (!conn->Query(sql))
    {
        return std::nullopt;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return std::nullopt;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    std::optional<CosmeticActionRecord> action;
    if (row != nullptr)
    {
        action = ReadAction(row);
    }
    mysql_free_result(result);
    return action;
}

std::optional<CosmeticActionRecord> MySqlCosmeticRepository::FindRefund(
    uint64_t steam_id, const std::string& external_ref)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return std::nullopt;
    }

    const std::string sql = std::string("SELECT ") + kActionColumns +
                            " FROM cosmetic_grant WHERE action = '" +
                            std::string(COSMETIC_ACTION_REFUND) + "' AND steam_id = " +
                            std::to_string(steam_id) + " AND external_ref = " +
                            Quote(*conn, external_ref) + " LIMIT 1";
    if (!conn->Query(sql))
    {
        return std::nullopt;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return std::nullopt;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    std::optional<CosmeticActionRecord> action;
    if (row != nullptr)
    {
        action = ReadAction(row);
    }
    mysql_free_result(result);
    return action;
}

bool MySqlCosmeticRepository::CreateGrant(const CosmeticActionRecord& action,
                                          const CosmeticInventoryRecord& inventory)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        return false;
    }

    const std::string insert_action = std::string(kActionInsert) + ActionValues(*conn, action);
    if (!conn->Execute(insert_action))
    {
        const bool duplicate = conn->GetErrorNo() == kDuplicateEntry;
        conn->Execute("ROLLBACK");
        if (!duplicate)
        {
            LOG_ERROR("CreateGrant failed at cosmetic_grant: steam_id={}, key={}", action.steam_id,
                      action.idempotency_key);
        }
        return false;
    }

    const std::string insert_inventory =
        "INSERT INTO cosmetic_inventory (steam_id, grant_id, cosmetic_id, steam_item_id, state, "
        "acquired_at, updated_at, last_synced_at) VALUES (" +
        std::to_string(action.steam_id) + ", " + Quote(*conn, inventory.grant_id) + ", " +
        Quote(*conn, inventory.cosmetic_id) + ", " + std::to_string(inventory.steam_item_id) +
        ", " + std::to_string(inventory.state) + ", " +
        std::to_string(inventory.acquired_at) + ", " + std::to_string(inventory.updated_at) +
        ", " + std::to_string(inventory.last_synced_at) + ")";
    if (!conn->Execute(insert_inventory))
    {
        conn->Execute("ROLLBACK");
        LOG_ERROR("CreateGrant failed at cosmetic_inventory: steam_id={}, grant_id={}",
                  action.steam_id, inventory.grant_id);
        return false;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        return false;
    }
    return true;
}

bool MySqlCosmeticRepository::ApplyStateChange(const CosmeticActionRecord& action,
                                               int32_t new_state, uint64_t now)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        return false;
    }

    const std::string insert_action = std::string(kActionInsert) + ActionValues(*conn, action);
    if (!conn->Execute(insert_action))
    {
        const bool duplicate = conn->GetErrorNo() == kDuplicateEntry;
        conn->Execute("ROLLBACK");
        if (!duplicate)
        {
            LOG_ERROR("ApplyStateChange failed at cosmetic_grant: steam_id={}, key={}",
                      action.steam_id, action.idempotency_key);
        }
        return false;
    }

    const std::string update =
        "UPDATE cosmetic_inventory SET state = " + std::to_string(new_state) +
        ", updated_at = " + std::to_string(now) + " WHERE steam_id = " +
        std::to_string(action.steam_id) + " AND grant_id = " + Quote(*conn, action.grant_id);
    if (!conn->Execute(update) || conn->GetAffectedRows() == 0)
    {
        conn->Execute("ROLLBACK");
        return false;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        return false;
    }
    return true;
}

std::optional<CosmeticInventoryRecord> MySqlCosmeticRepository::FindInventory(
    uint64_t steam_id, const std::string& grant_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return std::nullopt;
    }

    const std::string sql = std::string("SELECT ") + kInventoryColumns +
                            " FROM cosmetic_inventory WHERE steam_id = " +
                            std::to_string(steam_id) + " AND grant_id = " + Quote(*conn, grant_id) +
                            " LIMIT 1";
    if (!conn->Query(sql))
    {
        return std::nullopt;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return std::nullopt;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    std::optional<CosmeticInventoryRecord> record;
    if (row != nullptr)
    {
        record = ReadInventory(row);
    }
    mysql_free_result(result);
    return record;
}

std::vector<CosmeticInventoryRecord> MySqlCosmeticRepository::ListInventory(
    uint64_t steam_id, uint32_t offset, uint32_t limit, uint32_t* total)
{
    std::vector<CosmeticInventoryRecord> records;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        if (total != nullptr)
        {
            *total = 0;
        }
        return records;
    }

    const std::string count_sql =
        "SELECT COUNT(*) FROM cosmetic_inventory WHERE steam_id = " + std::to_string(steam_id);
    if (conn->Query(count_sql))
    {
        MYSQL_RES* result = conn->GetResult();
        MYSQL_ROW row = result != nullptr ? mysql_fetch_row(result) : nullptr;
        if (total != nullptr)
        {
            *total = row != nullptr ? static_cast<uint32_t>(RowU64(row, 0)) : 0;
        }
        if (result != nullptr)
        {
            mysql_free_result(result);
        }
    }
    else if (total != nullptr)
    {
        *total = 0;
    }

    const std::string sql = std::string("SELECT ") + kInventoryColumns +
                            " FROM cosmetic_inventory WHERE steam_id = " +
                            std::to_string(steam_id) +
                            " ORDER BY acquired_at DESC, grant_id DESC LIMIT " +
                            std::to_string(limit) + " OFFSET " + std::to_string(offset);
    if (!conn->Query(sql))
    {
        return records;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return records;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        records.push_back(ReadInventory(row));
    }
    mysql_free_result(result);
    return records;
}

std::optional<CosmeticInventoryRecord> MySqlCosmeticRepository::LatestOwned(uint64_t steam_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return std::nullopt;
    }

    const std::string sql = std::string("SELECT ") + kInventoryColumns +
                            " FROM cosmetic_inventory WHERE steam_id = " +
                            std::to_string(steam_id) + " AND state = " +
                            std::to_string(COSMETIC_STATE_OWNED) +
                            " ORDER BY acquired_at DESC, grant_id DESC LIMIT 1";
    if (!conn->Query(sql))
    {
        return std::nullopt;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return std::nullopt;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    std::optional<CosmeticInventoryRecord> record;
    if (row != nullptr)
    {
        record = ReadInventory(row);
    }
    mysql_free_result(result);
    return record;
}

uint64_t MySqlCosmeticRepository::LastSyncedAt(uint64_t steam_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return 0;
    }

    const std::string sql =
        "SELECT MAX(last_synced_at) FROM cosmetic_inventory WHERE steam_id = " +
        std::to_string(steam_id);
    if (!conn->Query(sql))
    {
        return 0;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return 0;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    const uint64_t synced_at = RowU64(row, 0);
    mysql_free_result(result);
    return synced_at;
}

std::vector<CosmeticInventoryRecord> MySqlCosmeticRepository::ListAll(uint64_t steam_id)
{
    std::vector<CosmeticInventoryRecord> records;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return records;
    }

    const std::string sql = std::string("SELECT ") + kInventoryColumns +
                            " FROM cosmetic_inventory WHERE steam_id = " +
                            std::to_string(steam_id) + " ORDER BY grant_id";
    if (!conn->Query(sql))
    {
        return records;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return records;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        records.push_back(ReadInventory(row));
    }
    mysql_free_result(result);
    return records;
}

std::vector<uint64_t> MySqlCosmeticRepository::ListTrackedSteamIds(uint32_t limit)
{
    std::vector<uint64_t> ids;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return ids;
    }

    const std::string sql =
        "SELECT DISTINCT steam_id FROM cosmetic_inventory ORDER BY steam_id LIMIT " +
        std::to_string(limit);
    if (!conn->Query(sql))
    {
        return ids;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return ids;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        ids.push_back(RowU64(row, 0));
    }
    mysql_free_result(result);
    return ids;
}

bool MySqlCosmeticRepository::UpsertSteamItem(uint64_t steam_id,
                                              const CosmeticInventoryRecord& record, uint64_t now)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    // 先按 grant_id 匹配，再按 steam_item_id 匹配（同一件 Steam 物品回填到既有行）
    std::string existing_grant_id;
    for (const std::string& where :
         {std::string("grant_id = ") + Quote(*conn, record.grant_id),
          record.steam_item_id != 0
              ? std::string("steam_item_id = ") + std::to_string(record.steam_item_id)
              : std::string()})
    {
        if (where.empty())
        {
            continue;
        }
        const std::string sql = "SELECT grant_id FROM cosmetic_inventory WHERE steam_id = " +
                                std::to_string(steam_id) + " AND (" + where + ") LIMIT 1";
        if (!conn->Query(sql))
        {
            return false;
        }
        MYSQL_RES* result = conn->GetResult();
        if (result == nullptr)
        {
            return false;
        }
        MYSQL_ROW row = mysql_fetch_row(result);
        if (row != nullptr)
        {
            existing_grant_id = RowString(row, 0);
        }
        mysql_free_result(result);
        if (!existing_grant_id.empty())
        {
            break;
        }
    }

    if (!existing_grant_id.empty())
    {
        const std::string update =
            "UPDATE cosmetic_inventory SET cosmetic_id = " + Quote(*conn, record.cosmetic_id) +
            ", steam_item_id = " + std::to_string(record.steam_item_id) + ", state = " +
            std::to_string(COSMETIC_STATE_OWNED) + ", updated_at = " + std::to_string(now) +
            ", last_synced_at = " + std::to_string(now) + " WHERE steam_id = " +
            std::to_string(steam_id) + " AND grant_id = " + Quote(*conn, existing_grant_id);
        conn->Execute(update);
        return false;  // 已存在，本次只做回填/刷新，不算新增
    }

    const std::string insert =
        "INSERT INTO cosmetic_inventory (steam_id, grant_id, cosmetic_id, steam_item_id, state, "
        "acquired_at, updated_at, last_synced_at) VALUES (" +
        std::to_string(steam_id) + ", " + Quote(*conn, record.grant_id) + ", " +
        Quote(*conn, record.cosmetic_id) + ", " + std::to_string(record.steam_item_id) + ", " +
        std::to_string(COSMETIC_STATE_OWNED) + ", " + std::to_string(record.acquired_at) + ", " +
        std::to_string(now) + ", " + std::to_string(now) + ")";
    return conn->Execute(insert);
}

bool MySqlCosmeticRepository::MarkRevoked(uint64_t steam_id, const std::string& grant_id,
                                          uint64_t now)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const std::string sql =
        "UPDATE cosmetic_inventory SET state = " + std::to_string(COSMETIC_STATE_REVOKED) +
        ", updated_at = " + std::to_string(now) + " WHERE steam_id = " + std::to_string(steam_id) +
        " AND grant_id = " + Quote(*conn, grant_id) + " AND state <> " +
        std::to_string(COSMETIC_STATE_REVOKED);
    return conn->Execute(sql) && conn->GetAffectedRows() > 0;
}

bool MySqlCosmeticRepository::TouchSyncedAt(uint64_t steam_id, uint64_t now)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const std::string sql = "UPDATE cosmetic_inventory SET last_synced_at = " +
                            std::to_string(now) + " WHERE steam_id = " + std::to_string(steam_id);
    return conn->Execute(sql);
}

bool MySqlCosmeticRepository::RecordMarketChange(uint64_t steam_id, const MarketChangeRecord& change,
                                                 uint64_t window_start, uint64_t window_end,
                                                 uint64_t now)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const std::string sql =
        "INSERT IGNORE INTO market_reconciliation (steam_id, cosmetic_id, steam_item_id, "
        "owner_steam_id, changed_at, window_start, window_end, recorded_at) VALUES (" +
        std::to_string(steam_id) + ", " + Quote(*conn, change.cosmetic_id) + ", " +
        std::to_string(change.steam_item_id) + ", " + std::to_string(change.owner_steam_id) + ", " +
        std::to_string(change.changed_at) + ", " + std::to_string(window_start) + ", " +
        std::to_string(window_end) + ", " + std::to_string(now) + ")";
    return conn->Execute(sql) && conn->GetAffectedRows() > 0;
}

std::vector<CosmeticBackfillCandidate> MySqlCosmeticRepository::ListPendingBackfill(
    uint32_t limit, uint64_t after_steam_id, const std::string& after_grant_id)
{
    std::vector<CosmeticBackfillCandidate> candidates;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return candidates;
    }

    const std::string sql =
        std::string("SELECT steam_id, ") + kInventoryColumns +
        " FROM cosmetic_inventory WHERE state = " + std::to_string(COSMETIC_STATE_OWNED) +
        " AND steam_item_id = 0 AND (steam_id > " + std::to_string(after_steam_id) +
        " OR (steam_id = " + std::to_string(after_steam_id) + " AND grant_id > " +
        Quote(*conn, after_grant_id) + ")) ORDER BY steam_id, grant_id LIMIT " +
        std::to_string(limit);
    if (!conn->Query(sql))
    {
        return candidates;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return candidates;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        CosmeticBackfillCandidate candidate;
        candidate.steam_id = RowU64(row, 0);
        candidate.record = ReadInventory(row, 1);
        candidates.push_back(std::move(candidate));
    }
    mysql_free_result(result);
    return candidates;
}

bool MySqlCosmeticRepository::BackfillSteamItem(uint64_t steam_id, const std::string& grant_id,
                                                uint64_t steam_item_id, uint64_t now)
{
    if (steam_item_id == 0)
    {
        return false;
    }

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const std::string sql =
        "UPDATE cosmetic_inventory SET steam_item_id = " + std::to_string(steam_item_id) +
        ", backfill_attempts = backfill_attempts + 1, last_backfill_at = " +
        std::to_string(now) + ", last_backfill_error = '', updated_at = " + std::to_string(now) +
        " WHERE steam_id = " + std::to_string(steam_id) + " AND grant_id = " +
        Quote(*conn, grant_id) + " AND state = " + std::to_string(COSMETIC_STATE_OWNED) +
        " AND steam_item_id = 0";
    return conn->Execute(sql) && conn->GetAffectedRows() > 0;
}

bool MySqlCosmeticRepository::RecordBackfillFailure(uint64_t steam_id, const std::string& grant_id,
                                                    const std::string& error, uint64_t now)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const std::string sql =
        "UPDATE cosmetic_inventory SET backfill_attempts = backfill_attempts + 1, "
        "last_backfill_at = " + std::to_string(now) + ", last_backfill_error = " +
        Quote(*conn, error.substr(0, 255)) + " WHERE steam_id = " + std::to_string(steam_id) +
        " AND grant_id = " + Quote(*conn, grant_id);
    return conn->Execute(sql);
}
