#include "MySqlItemRepository.h"

#include "ItemSigner.h"
#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <memory>
#include <sstream>
#include <tuple>
#include <unordered_map>

namespace
{
using Json = nlohmann::json;

constexpr const char* kInstanceColumns =
    "instance_id, steam_id, item_id, count, bound, slot_index, version, acquired_at, source, run_id, "
    "drop_uid, container, season_id, expires_at";

std::string Escape(DBConnection* conn, const std::string& value)
{
    return "'" + conn->EscapeString(value) + "'";
}

ItemInstanceRecord ReadInstance(MYSQL_ROW row)
{
    ItemInstanceRecord record;
    record.instance_id = row[0] ? row[0] : "";
    record.steam_id = row[1] ? std::stoull(row[1]) : 0;
    record.item_id = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
    record.count = row[3] ? static_cast<uint32_t>(std::stoul(row[3])) : 0;
    record.bound = row[4] != nullptr && std::string(row[4]) == "1";
    record.slot_index = row[5] ? std::stoi(row[5]) : -1;
    record.version = row[6] ? static_cast<uint32_t>(std::stoul(row[6])) : 0;
    record.acquired_at = row[7] ? std::stoull(row[7]) : 0;
    record.source = row[8] ? row[8] : "";
    record.run_id = row[9] ? row[9] : "";
    record.drop_uid = row[10] ? row[10] : "";
    record.container = row[11] ? static_cast<uint32_t>(std::stoul(row[11])) : 0;
    record.season_id = row[12] ? row[12] : "";
    record.expires_at = row[13] ? std::stoull(row[13]) : 0;
    return record;
}

std::string CommitToJson(const CommitRunResult& result)
{
    Json json = {
        {"error_code", result.error_code},
        {"run_id", result.run_id},
        {"snapshot_sha", result.snapshot_sha},
        {"result_sig", result.result_sig},
        {"granted_instance_ids", result.granted_instance_ids},
        {"total_item_count", result.total_item_count},
    };
    return json.dump();
}

std::string RollbackToJson(const RollbackRunResult& result)
{
    Json json = {
        {"error_code", result.error_code},
        {"run_id", result.run_id},
        {"removed_instance_count", result.removed_instance_count},
        {"removed_item_count", result.removed_item_count},
    };
    return json.dump();
}

std::string GrantToJson(const GrantResult& result)
{
    Json json = {
        {"error_code", result.error_code},
        {"granted_instance_ids", result.granted_instance_ids},
        {"total_item_count", result.total_item_count},
    };
    return json.dump();
}

bool ReadIdempotency(DBConnection* conn, const std::string& key, std::string& operation,
                     std::string& payload)
{
    if (key.empty())
    {
        return false;
    }

    const std::string sql = "SELECT operation, result_json FROM item_idempotency WHERE idempotency_key = " +
                            Escape(conn, key);
    if (!conn->Query(sql))
    {
        return false;
    }

    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return false;
    }

    bool found = false;
    MYSQL_ROW row = mysql_fetch_row(result);
    if (row != nullptr)
    {
        operation = row[0] ? row[0] : "";
        payload = row[1] ? row[1] : "";
        found = true;
    }
    mysql_free_result(result);
    return found;
}

bool SaveIdempotency(DBConnection* conn, const std::string& key, const std::string& operation,
                     const std::string& payload)
{
    if (key.empty())
    {
        return true;
    }

    std::ostringstream sql;
    sql << "INSERT INTO item_idempotency (idempotency_key, operation, result_json, created_at) VALUES ("
        << Escape(conn, key) << ", " << Escape(conn, operation) << ", " << Escape(conn, payload)
        << ", " << GetCurrentTimestamp() << ") "
        << "ON DUPLICATE KEY UPDATE result_json = VALUES(result_json)";
    return conn->Execute(sql.str());
}

bool InsertLedger(DBConnection* conn, const ItemInstanceRecord& instance, int32_t delta,
                  const std::string& reason, const std::string& idempotency_key)
{
    std::ostringstream sql;
    sql << "INSERT INTO item_ledger (steam_id, instance_id, item_id, delta, reason, run_id, drop_uid, "
        << "idempotency_key, version, created_at) VALUES ("
        << instance.steam_id << ", " << Escape(conn, instance.instance_id) << ", " << instance.item_id
        << ", " << delta << ", " << Escape(conn, reason) << ", " << Escape(conn, instance.run_id)
        << ", " << Escape(conn, instance.drop_uid) << ", " << Escape(conn, idempotency_key) << ", "
        << instance.version << ", " << GetCurrentTimestamp() << ")";
    return conn->Execute(sql.str());
}

bool InsertInstance(DBConnection* conn, const ItemInstanceRecord& record)
{
    std::ostringstream sql;
    sql << "INSERT INTO item_instance (" << kInstanceColumns << ") VALUES ("
        << Escape(conn, record.instance_id) << ", " << record.steam_id << ", " << record.item_id << ", "
        << record.count << ", " << (record.bound ? 1 : 0) << ", " << record.slot_index << ", "
        << record.version << ", " << record.acquired_at << ", " << Escape(conn, record.source) << ", "
        << Escape(conn, record.run_id) << ", " << Escape(conn, record.drop_uid) << ", "
        << record.container << ", " << Escape(conn, record.season_id) << ", " << record.expires_at << ")";
    return conn->Execute(sql.str());
}

ItemInstanceRecord BuildInstance(uint64_t steam_id, const std::string& drop_uid, uint32_t item_id,
                                 uint32_t count, bool bound, const std::string& source,
                                 const std::string& run_id)
{
    ItemInstanceRecord record;
    record.instance_id = ItemSigner::ComputeInstanceId(steam_id, drop_uid);
    record.steam_id = steam_id;
    record.item_id = item_id;
    record.count = count;
    record.bound = bound;
    record.slot_index = -1;
    record.version = 1;
    record.acquired_at = GetCurrentTimestamp();
    record.source = source;
    record.run_id = run_id;
    record.drop_uid = drop_uid;
    return record;
}

bool DropUidExists(DBConnection* conn, const std::string& drop_uid)
{
    const std::string sql = "SELECT 1 FROM item_instance WHERE drop_uid = " + Escape(conn, drop_uid) + " LIMIT 1";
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
    const bool exists = row != nullptr;
    mysql_free_result(result);
    return exists;
}
}

std::vector<ItemInstanceRecord> MySqlItemRepository::GetInventory(uint64_t steam_id)
{
    std::vector<ItemInstanceRecord> result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return result;
    }

    std::ostringstream sql;
    sql << "SELECT " << kInstanceColumns << " FROM item_instance WHERE steam_id = " << steam_id
        << " ORDER BY acquired_at, instance_id";
    if (conn->Query(sql.str()))
    {
        if (MYSQL_RES* rows = conn->GetResult())
        {
            MYSQL_ROW row = nullptr;
            while ((row = mysql_fetch_row(rows)) != nullptr)
            {
                result.push_back(ReadInstance(row));
            }
            mysql_free_result(rows);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

std::optional<ItemInstanceRecord> MySqlItemRepository::GetInstance(uint64_t steam_id,
                                                                  const std::string& instance_id)
{
    std::optional<ItemInstanceRecord> result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return result;
    }

    std::ostringstream sql;
    sql << "SELECT " << kInstanceColumns << " FROM item_instance WHERE steam_id = " << steam_id
        << " AND instance_id = " << Escape(conn.get(), instance_id) << " LIMIT 1";
    if (conn->Query(sql.str()))
    {
        if (MYSQL_RES* rows = conn->GetResult())
        {
            MYSQL_ROW row = mysql_fetch_row(rows);
            if (row != nullptr)
            {
                result = ReadInstance(row);
            }
            mysql_free_result(rows);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

std::vector<ItemInstanceRecord> MySqlItemRepository::GetLoadout(uint64_t steam_id)
{
    std::vector<ItemInstanceRecord> result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return result;
    }

    std::ostringstream sql;
    sql << "SELECT " << kInstanceColumns << " FROM item_instance WHERE steam_id = " << steam_id
        << " AND slot_index >= 0 ORDER BY slot_index";
    if (conn->Query(sql.str()))
    {
        if (MYSQL_RES* rows = conn->GetResult())
        {
            MYSQL_ROW row = nullptr;
            while ((row = mysql_fetch_row(rows)) != nullptr)
            {
                result.push_back(ReadInstance(row));
            }
            mysql_free_result(rows);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

std::optional<RunSnapshotRecord> MySqlItemRepository::GetRunSnapshot(const std::string& run_id)
{
    std::optional<RunSnapshotRecord> result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return result;
    }

    const std::string sql =
        "SELECT run_id, steam_id, snapshot_sha, result_sig, drops_json, committed, rolled_back, "
        "created_at, committed_at FROM item_run_snapshot WHERE run_id = " + Escape(conn.get(), run_id) + " LIMIT 1";

    if (conn->Query(sql))
    {
        if (MYSQL_RES* rows = conn->GetResult())
        {
            MYSQL_ROW row = mysql_fetch_row(rows);
            if (row != nullptr)
            {
                RunSnapshotRecord record;
                record.run_id = row[0] ? row[0] : "";
                record.steam_id = row[1] ? std::stoull(row[1]) : 0;
                record.snapshot_sha = row[2] ? row[2] : "";
                record.result_sig = row[3] ? row[3] : "";
                record.committed = row[5] != nullptr && std::string(row[5]) == "1";
                record.rolled_back = row[6] != nullptr && std::string(row[6]) == "1";
                record.created_at = row[7] ? std::stoull(row[7]) : 0;
                record.committed_at = row[8] ? std::stoull(row[8]) : 0;

                if (row[4] != nullptr)
                {
                    try
                    {
                        const auto drops = Json::parse(row[4]);
                        for (const auto& drop : drops)
                        {
                            RunDropInput input;
                            input.drop_uid = drop.value("drop_uid", "");
                            input.item_id = drop.value("item_id", 0u);
                            input.count = drop.value("count", 0u);
                            input.bound = drop.value("bound", false);
                            record.drops.push_back(input);
                        }
                    }
                    catch (const std::exception& e)
                    {
                        LOG_WARN("Failed to parse drops_json for run {}: {}", run_id, e.what());
                    }
                }

                result = record;
            }
            mysql_free_result(rows);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

LedgerPage MySqlItemRepository::GetLedger(uint64_t steam_id, uint32_t offset, uint32_t limit)
{
    LedgerPage page;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return page;
    }

    std::ostringstream count_sql;
    count_sql << "SELECT COUNT(*) FROM item_ledger WHERE steam_id = " << steam_id;
    if (conn->Query(count_sql.str()))
    {
        if (MYSQL_RES* rows = conn->GetResult())
        {
            MYSQL_ROW row = mysql_fetch_row(rows);
            if (row != nullptr && row[0] != nullptr)
            {
                page.total = std::stoull(row[0]);
            }
            mysql_free_result(rows);
        }
    }

    std::ostringstream sql;
    sql << "SELECT ledger_id, instance_id, item_id, delta, reason, run_id, drop_uid, idempotency_key, "
        << "version, created_at FROM item_ledger WHERE steam_id = " << steam_id
        << " ORDER BY ledger_id LIMIT " << offset << ", " << limit;
    if (conn->Query(sql.str()))
    {
        if (MYSQL_RES* rows = conn->GetResult())
        {
            MYSQL_ROW row = nullptr;
            while ((row = mysql_fetch_row(rows)) != nullptr)
            {
                ItemLedgerRecord record;
                record.steam_id = steam_id;
                record.ledger_id = row[0] ? std::stoull(row[0]) : 0;
                record.instance_id = row[1] ? row[1] : "";
                record.item_id = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
                record.delta = row[3] ? std::stoi(row[3]) : 0;
                record.reason = row[4] ? row[4] : "";
                record.run_id = row[5] ? row[5] : "";
                record.drop_uid = row[6] ? row[6] : "";
                record.idempotency_key = row[7] ? row[7] : "";
                record.version = row[8] ? static_cast<uint32_t>(std::stoul(row[8])) : 0;
                record.created_at = row[9] ? std::stoull(row[9]) : 0;
                page.entries.push_back(record);
            }
            mysql_free_result(rows);
        }
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return page;
}

CommitRunResult MySqlItemRepository::CommitRun(const CommitRunRequest& request)
{
    CommitRunResult result;
    result.run_id = request.run_id;
    result.snapshot_sha = request.snapshot_sha;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    std::string operation;
    std::string payload;
    if (ReadIdempotency(conn.get(), request.idempotency_key, operation, payload))
    {
        if (operation != "commit_run")
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            DatabasePool::Instance().ReturnConnection(std::move(conn));
            return result;
        }
        try
        {
            const auto json = Json::parse(payload);
            result.error_code = json.value("error_code", 0);
            result.run_id = json.value("run_id", request.run_id);
            result.snapshot_sha = json.value("snapshot_sha", request.snapshot_sha);
            result.result_sig = json.value("result_sig", "");
            result.granted_instance_ids = json.value("granted_instance_ids", std::vector<std::string>{});
            result.total_item_count = json.value("total_item_count", 0u);
            result.replayed = true;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("Failed to parse idempotency payload: {}", e.what());
            result.error_code = ErrorCode::DATABASE_ERROR;
        }
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    for (const auto& drop : request.drops)
    {
        if (DropUidExists(conn.get(), drop.drop_uid))
        {
            result.error_code = ErrorCode::DUPLICATE_DROP;
            DatabasePool::Instance().ReturnConnection(std::move(conn));
            return result;
        }
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    bool ok = true;
    std::vector<ItemInstanceRecord> created;
    for (const auto& drop : request.drops)
    {
        ItemInstanceRecord record = BuildInstance(request.steam_id, drop.drop_uid, drop.item_id,
                                                  drop.count, drop.bound, "run_drop", request.run_id);
        if (!InsertInstance(conn.get(), record) ||
            !InsertLedger(conn.get(), record, static_cast<int32_t>(drop.count), "run_commit",
                          request.idempotency_key))
        {
            ok = false;
            break;
        }
        result.granted_instance_ids.push_back(record.instance_id);
        result.total_item_count += drop.count;
        created.push_back(record);
    }

    if (ok)
    {
        result.result_sig = ItemSigner::ComputeResultSig(request.run_id, result.granted_instance_ids);

        Json drops = Json::array();
        for (const auto& drop : request.drops)
        {
            drops.push_back({{"drop_uid", drop.drop_uid},
                             {"item_id", drop.item_id},
                             {"count", drop.count},
                             {"bound", drop.bound}});
        }

        const uint64_t now = GetCurrentTimestamp();
        std::ostringstream sql;
        sql << "INSERT INTO item_run_snapshot (run_id, steam_id, snapshot_sha, result_sig, drops_json, "
            << "committed, rolled_back, created_at, committed_at) VALUES ("
            << Escape(conn.get(), request.run_id) << ", " << request.steam_id << ", "
            << Escape(conn.get(), request.snapshot_sha) << ", " << Escape(conn.get(), result.result_sig)
            << ", " << Escape(conn.get(), drops.dump()) << ", 1, 0, " << now << ", " << now << ")";
        ok = conn->Execute(sql.str());
    }

    if (ok)
    {
        result.error_code = ErrorCode::SUCCESS;
        ok = SaveIdempotency(conn.get(), request.idempotency_key, "commit_run", CommitToJson(result));
    }

    if (!ok)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        result.granted_instance_ids.clear();
        result.total_item_count = 0;
        result.result_sig.clear();
    }
    else if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

RollbackRunResult MySqlItemRepository::RollbackRun(const RollbackRunRequest& request)
{
    RollbackRunResult result;
    result.run_id = request.run_id;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    std::string operation;
    std::string payload;
    if (ReadIdempotency(conn.get(), request.idempotency_key, operation, payload))
    {
        if (operation != "rollback_run")
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            DatabasePool::Instance().ReturnConnection(std::move(conn));
            return result;
        }
        try
        {
            const auto json = Json::parse(payload);
            result.error_code = json.value("error_code", 0);
            result.run_id = json.value("run_id", request.run_id);
            result.removed_instance_count = json.value("removed_instance_count", 0u);
            result.removed_item_count = json.value("removed_item_count", 0u);
            result.replayed = true;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("Failed to parse rollback payload: {}", e.what());
            result.error_code = ErrorCode::DATABASE_ERROR;
        }
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    bool ok = true;
    bool rolled_back = false;
    std::ostringstream snapshot_sql;
    snapshot_sql << "SELECT rolled_back FROM item_run_snapshot WHERE run_id = "
                 << Escape(conn.get(), request.run_id) << " AND steam_id = " << request.steam_id
                 << " FOR UPDATE";
    if (!conn->Query(snapshot_sql.str()))
    {
        ok = false;
    }
    else
    {
        MYSQL_RES* rows = conn->GetResult();
        MYSQL_ROW row = rows ? mysql_fetch_row(rows) : nullptr;
        if (row == nullptr)
        {
            ok = false;
            result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        }
        else
        {
            rolled_back = row[0] != nullptr && std::string(row[0]) == "1";
        }
        if (rows)
        {
            mysql_free_result(rows);
        }
    }

    if (ok && !rolled_back)
    {
        std::vector<ItemInstanceRecord> instances;
        std::ostringstream select_sql;
        select_sql << "SELECT " << kInstanceColumns << " FROM item_instance WHERE run_id = "
                   << Escape(conn.get(), request.run_id) << " AND steam_id = " << request.steam_id
                   << " FOR UPDATE";
        if (conn->Query(select_sql.str()))
        {
            if (MYSQL_RES* rows = conn->GetResult())
            {
                MYSQL_ROW row = nullptr;
                while ((row = mysql_fetch_row(rows)) != nullptr)
                {
                    instances.push_back(ReadInstance(row));
                }
                mysql_free_result(rows);
            }
        }
        else
        {
            ok = false;
        }

        for (const auto& instance : instances)
        {
            if (!conn->Execute("DELETE FROM item_instance WHERE instance_id = " +
                               Escape(conn.get(), instance.instance_id)) ||
                !InsertLedger(conn.get(), instance, -static_cast<int32_t>(instance.count),
                              "run_rollback", request.idempotency_key))
            {
                ok = false;
                break;
            }
            result.removed_item_count += instance.count;
            ++result.removed_instance_count;
        }

        if (ok)
        {
            std::ostringstream update_sql;
            update_sql << "UPDATE item_run_snapshot SET rolled_back = 1 WHERE run_id = "
                       << Escape(conn.get(), request.run_id);
            ok = conn->Execute(update_sql.str());
        }
    }
    else if (ok && rolled_back)
    {
        result.replayed = true;
    }

    if (ok)
    {
        result.error_code = ErrorCode::SUCCESS;
        ok = SaveIdempotency(conn.get(), request.idempotency_key, "rollback_run",
                             RollbackToJson(result));
    }

    if (!ok)
    {
        conn->Execute("ROLLBACK");
        if (result.error_code == ErrorCode::SUCCESS)
        {
            result.error_code = ErrorCode::DATABASE_ERROR;
        }
        result.removed_instance_count = 0;
        result.removed_item_count = 0;
    }
    else if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

GrantResult MySqlItemRepository::GrantLocked(const GrantRequest& request,
                                            const std::string& drop_prefix,
                                            const std::string& reason)
{
    GrantResult result;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    std::string operation;
    std::string payload;
    if (ReadIdempotency(conn.get(), request.idempotency_key, operation, payload))
    {
        if (operation != "grant")
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            DatabasePool::Instance().ReturnConnection(std::move(conn));
            return result;
        }
        try
        {
            const auto json = Json::parse(payload);
            result.error_code = json.value("error_code", 0);
            result.granted_instance_ids = json.value("granted_instance_ids", std::vector<std::string>{});
            result.total_item_count = json.value("total_item_count", 0u);
            result.replayed = true;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("Failed to parse grant payload: {}", e.what());
            result.error_code = ErrorCode::DATABASE_ERROR;
        }
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    std::vector<std::string> drop_uids;
    for (size_t i = 0; i < request.items.size(); ++i)
    {
        drop_uids.push_back(drop_prefix + ":" + std::to_string(i));
    }

    for (const auto& drop_uid : drop_uids)
    {
        if (DropUidExists(conn.get(), drop_uid))
        {
            result.error_code = ErrorCode::DUPLICATE_DROP;
            DatabasePool::Instance().ReturnConnection(std::move(conn));
            return result;
        }
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    bool ok = true;
    for (size_t i = 0; i < request.items.size(); ++i)
    {
        ItemInstanceRecord record = BuildInstance(request.steam_id, drop_uids[i], request.items[i].item_id,
                                                  request.items[i].count, request.items[i].bound,
                                                  request.source, "");
        if (!InsertInstance(conn.get(), record) ||
            !InsertLedger(conn.get(), record, static_cast<int32_t>(record.count), reason,
                          request.idempotency_key))
        {
            ok = false;
            break;
        }
        result.granted_instance_ids.push_back(record.instance_id);
        result.total_item_count += record.count;
    }

    if (ok)
    {
        result.error_code = ErrorCode::SUCCESS;
        ok = SaveIdempotency(conn.get(), request.idempotency_key, "grant", GrantToJson(result));
    }

    if (!ok)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        result.granted_instance_ids.clear();
        result.total_item_count = 0;
    }
    else if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

GrantResult MySqlItemRepository::GrantByMail(const GrantRequest& request)
{
    GrantResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!request.idempotency_key.empty())
    {
        std::string operation;
        std::string payload;
        if (ReadIdempotency(conn.get(), request.idempotency_key, operation, payload) &&
            operation == "mail_grant")
        {
            Json json = Json::parse(payload, nullptr, false);
            if (!json.is_discarded())
            {
                result.error_code = json.value("error_code", 0);
                result.mail_id = json.value("mail_id", std::string());
                result.attachment_count = json.value("attachment_count", 0u);
                result.total_item_count = json.value("total_item_count", 0u);
                result.replayed = true;
                return result;
            }
        }
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    // 同一 mail_id 重复补发视为重放
    uint32_t existing = 0;
    const std::string exists_sql = "SELECT COUNT(*) FROM item_mail WHERE mail_id = " +
                                   Escape(conn.get(), request.reference_id);
    if (conn->Query(exists_sql))
    {
        MYSQL_RES* exists_result = conn->GetResult();
        if (exists_result != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(exists_result);
            existing = row != nullptr && row[0] != nullptr ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
            mysql_free_result(exists_result);
        }
    }

    if (existing > 0)
    {
        uint32_t attachments = 0;
        uint64_t total_count = 0;
        const std::string count_sql =
            "SELECT COUNT(*), COALESCE(SUM(count), 0) FROM mail_attachment WHERE mail_id = " +
            Escape(conn.get(), request.reference_id);
        if (conn->Query(count_sql))
        {
            MYSQL_RES* count_result = conn->GetResult();
            if (count_result != nullptr)
            {
                MYSQL_ROW row = mysql_fetch_row(count_result);
                attachments = row != nullptr && row[0] != nullptr ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
                total_count = row != nullptr && row[1] != nullptr ? std::stoull(row[1]) : 0;
                mysql_free_result(count_result);
            }
        }

        result.error_code = 0;
        result.mail_id = request.reference_id;
        result.attachment_count = attachments;
        result.total_item_count = static_cast<uint32_t>(total_count);
        result.replayed = true;

        if (!request.idempotency_key.empty())
        {
            Json json = {
                {"error_code", result.error_code},
                {"mail_id", result.mail_id},
                {"attachment_count", result.attachment_count},
                {"total_item_count", result.total_item_count},
            };
            SaveIdempotency(conn.get(), request.idempotency_key, "mail_grant", json.dump());
        }
        conn->Execute("COMMIT");
        return result;
    }

    const uint64_t now = GetCurrentTimestamp();
    // 30 天有效期从邮件创建起算
    const uint64_t expires_at = now + ITEM_MAIL_EXPIRE_SECONDS;

    std::ostringstream insert_mail;
    insert_mail << "INSERT INTO item_mail (mail_id, steam_id, sender, title, mail_type, claimed, revoked, "
                   "created_at, expires_at) VALUES ("
                << Escape(conn.get(), request.reference_id) << ", " << request.steam_id << ", "
                << Escape(conn.get(), request.source.empty() ? "system" : request.source) << ", "
                << Escape(conn.get(), "补发邮件") << ", 2, 0, 0, " << now << ", " << expires_at << ")";
    if (!conn->Execute(insert_mail.str()))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    uint64_t index = 0;
    for (const auto& item : request.items)
    {
        const std::string attachment_id =
            request.reference_id + "-att-" + std::to_string(index++);
        const uint32_t container =
            item.container == 0 ? ITEM_CONTAINER_WAREHOUSE : item.container;
        std::ostringstream insert_attachment;
        insert_attachment
            << "INSERT INTO mail_attachment (attachment_id, mail_id, item_id, count, bound, container, "
               "season_id, expires_at, created_at) VALUES ("
            << Escape(conn.get(), attachment_id) << ", " << Escape(conn.get(), request.reference_id)
            << ", " << item.item_id << ", " << item.count << ", " << (item.bound ? 1 : 0) << ", "
            << container << ", '', 0, " << now << ")";
        if (!conn->Execute(insert_attachment.str()))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
        result.total_item_count += item.count;
    }
    result.attachment_count = static_cast<uint32_t>(request.items.size());

    // 单账号 100 封上限：把最旧可领取邮件顺延为过期，新邮件保留
    while (true)
    {
        const std::string count_sql =
            "SELECT COUNT(*) FROM item_mail WHERE steam_id = " + std::to_string(request.steam_id) +
            " AND claimed = 0 AND revoked = 0 AND expires_at > " + std::to_string(now);
        uint32_t claimable = 0;
        if (conn->Query(count_sql))
        {
            MYSQL_RES* count_result = conn->GetResult();
            if (count_result != nullptr)
            {
                MYSQL_ROW row = mysql_fetch_row(count_result);
                claimable = row != nullptr && row[0] != nullptr ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
                mysql_free_result(count_result);
            }
        }
        if (claimable < ITEM_MAILBOX_CAPACITY)
        {
            break;
        }

        const std::string oldest_sql =
            "SELECT mail_id FROM item_mail WHERE steam_id = " + std::to_string(request.steam_id) +
            " AND claimed = 0 AND revoked = 0 AND expires_at > " + std::to_string(now) +
            " ORDER BY created_at ASC LIMIT 1 FOR UPDATE";
        std::string oldest;
        if (conn->Query(oldest_sql))
        {
            MYSQL_RES* oldest_result = conn->GetResult();
            if (oldest_result != nullptr)
            {
                MYSQL_ROW row = mysql_fetch_row(oldest_result);
                if (row != nullptr && row[0] != nullptr)
                {
                    oldest = row[0];
                }
                mysql_free_result(oldest_result);
            }
        }
        if (oldest.empty())
        {
            break;
        }
        if (!conn->Execute("UPDATE item_mail SET expires_at = " + std::to_string(now) +
                           " WHERE mail_id = " + Escape(conn.get(), oldest)))
        {
            break;
        }
    }

    result.error_code = 0;
    result.mail_id = request.reference_id;

    if (!request.idempotency_key.empty())
    {
        Json json = {
            {"error_code", result.error_code},
            {"mail_id", result.mail_id},
            {"attachment_count", result.attachment_count},
            {"total_item_count", result.total_item_count},
        };
        if (!SaveIdempotency(conn.get(), request.idempotency_key, "mail_grant", json.dump()))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    return result;
}

GrantResult MySqlItemRepository::AdminGrant(const GrantRequest& request)
{
    const std::string reference = request.reference_id.empty() ? request.idempotency_key
                                                              : request.reference_id;
    return GrantLocked(request, "admin:" + reference, "admin_grant");
}

AdminRemoveResult MySqlItemRepository::AdminRemove(const AdminRemoveRequest& request)
{
    AdminRemoveResult result;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    bool ok = true;
    std::ostringstream sql;
    sql << "SELECT " << kInstanceColumns << " FROM item_instance WHERE steam_id = " << request.steam_id
        << " AND instance_id = " << Escape(conn.get(), request.instance_id) << " FOR UPDATE";
    if (!conn->Query(sql.str()))
    {
        ok = false;
    }
    else
    {
        MYSQL_RES* rows = conn->GetResult();
        MYSQL_ROW row = rows ? mysql_fetch_row(rows) : nullptr;
        if (row == nullptr)
        {
            result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
            ok = false;
        }
        else
        {
            ItemInstanceRecord record = ReadInstance(row);
            if (request.expected_version != 0 && record.version != request.expected_version)
            {
                result.error_code = ErrorCode::VERSION_CONFLICT;
                ok = false;
            }
            else
            {
                record.version += 1;
                ok = InsertLedger(conn.get(), record, -static_cast<int32_t>(record.count),
                                  "admin_remove", request.idempotency_key) &&
                     conn->Execute("DELETE FROM item_instance WHERE instance_id = " +
                                   Escape(conn.get(), request.instance_id));
                result.removed = ok;
            }
        }
        if (rows)
        {
            mysql_free_result(rows);
        }
    }

    if (ok)
    {
        result.error_code = ErrorCode::SUCCESS;
    }
    else
    {
        conn->Execute("ROLLBACK");
        if (result.error_code == ErrorCode::SUCCESS)
        {
            result.error_code = ErrorCode::DATABASE_ERROR;
        }
        result.removed = false;
    }

    if (ok && !conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        result.removed = false;
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

EquipResult MySqlItemRepository::UpdateSlot(const EquipRequest& request, int32_t new_slot)
{
    EquipResult result;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        DatabasePool::Instance().ReturnConnection(std::move(conn));
        return result;
    }

    bool ok = true;
    ItemInstanceRecord record;
    std::ostringstream sql;
    sql << "SELECT " << kInstanceColumns << " FROM item_instance WHERE steam_id = " << request.steam_id
        << " AND instance_id = " << Escape(conn.get(), request.instance_id) << " FOR UPDATE";
    if (!conn->Query(sql.str()))
    {
        ok = false;
    }
    else
    {
        MYSQL_RES* rows = conn->GetResult();
        MYSQL_ROW row = rows ? mysql_fetch_row(rows) : nullptr;
        if (row == nullptr)
        {
            result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
            ok = false;
        }
        else
        {
            record = ReadInstance(row);
        }
        if (rows)
        {
            mysql_free_result(rows);
        }
    }

    if (ok && record.version != request.expected_version)
    {
        result.error_code = ErrorCode::VERSION_CONFLICT;
        ok = false;
    }

    if (ok && new_slot >= static_cast<int32_t>(ITEM_EQUIP_SLOT_COUNT))
    {
        result.error_code = ErrorCode::INVALID_PARAMETER;
        ok = false;
    }

    if (ok && new_slot >= 0)
    {
        // 同槽位旧实例先卸下
        std::ostringstream clear_sql;
        clear_sql << "UPDATE item_instance SET slot_index = -1, version = version + 1 "
                  << "WHERE steam_id = " << request.steam_id << " AND slot_index = " << new_slot
                  << " AND instance_id <> " << Escape(conn.get(), request.instance_id);
        ok = conn->Execute(clear_sql.str());
    }

    if (ok)
    {
        record.slot_index = new_slot;
        record.version += 1;
        std::ostringstream update_sql;
        update_sql << "UPDATE item_instance SET slot_index = " << record.slot_index
                   << ", version = " << record.version << " WHERE instance_id = "
                   << Escape(conn.get(), record.instance_id)
                   << " AND version = " << request.expected_version;
        ok = conn->Execute(update_sql.str()) && InsertLedger(conn.get(), record, 0,
                                                            new_slot >= 0 ? "equip" : "unequip", "");
    }

    if (!ok)
    {
        conn->Execute("ROLLBACK");
        if (result.error_code == ErrorCode::SUCCESS)
        {
            result.error_code = ErrorCode::DATABASE_ERROR;
        }
    }
    else if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
    }
    else
    {
        result.error_code = ErrorCode::SUCCESS;
        result.instance = record;
    }

    DatabasePool::Instance().ReturnConnection(std::move(conn));
    return result;
}

EquipResult MySqlItemRepository::Equip(const EquipRequest& request)
{
    return UpdateSlot(request, static_cast<int32_t>(request.slot_index));
}

EquipResult MySqlItemRepository::Unequip(const EquipRequest& request)
{
    return UpdateSlot(request, -1);
}

namespace
{
const char* MySqlConsumeReasonName(int32_t reason)
{
    switch (reason)
    {
        case CONSUME_REASON_BREAKTHROUGH:
            return "consume:breakthrough";
        case CONSUME_REASON_VARIANT_UNLOCK:
            return "consume:variant_unlock";
        case CONSUME_REASON_OTHER:
            return "consume:other";
        case CONSUME_REASON_USE_ITEM:
            return "consume:use_item";
        default:
            return "consume:unspecified";
    }
}

std::string ConsumeToJson(const ConsumeResult& result)
{
    Json json = {
        {"error_code", result.error_code},
        {"result_sig", result.result_sig},
        {"inventory_version", result.inventory_version},
    };
    return json.dump();
}

ConsumeResult ConsumeFromJson(const std::string& payload)
{
    ConsumeResult result;
    Json json = Json::parse(payload, nullptr, false);
    if (json.is_discarded())
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    result.error_code = json.value("error_code", 0);
    result.result_sig = json.value("result_sig", std::string());
    result.inventory_version = json.value("inventory_version", 0u);
    return result;
}

std::string RevokeToJson(const RevokeResult& result)
{
    Json json = {{"error_code", result.error_code}, {"revoked", result.revoked}};
    return json.dump();
}

std::string UnlockToJson(const UnlockGateResult& result)
{
    Json json = {
        {"error_code", result.error_code},
        {"tower_id", result.gate.tower_id},
        {"gate_id", result.gate.gate_id},
        {"required_fragments", result.gate.required_fragments},
        {"current_fragments", result.gate.current_fragments},
        {"unlocked", result.gate.unlocked},
        {"unlocked_at", result.gate.unlocked_at},
    };
    return json.dump();
}

UnlockGateResult UnlockFromJson(const std::string& payload)
{
    UnlockGateResult result;
    Json json = Json::parse(payload, nullptr, false);
    if (json.is_discarded())
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    result.error_code = json.value("error_code", 0);
    result.gate.tower_id = json.value("tower_id", std::string());
    result.gate.gate_id = json.value("gate_id", 0u);
    result.gate.required_fragments = json.value("required_fragments", TOWER_GATE_REQUIRED_FRAGMENTS);
    result.gate.current_fragments = json.value("current_fragments", 0u);
    result.gate.unlocked = json.value("unlocked", false);
    result.gate.unlocked_at = json.value("unlocked_at", 0ull);
    return result;
}

bool LockInventoryVersion(DBConnection* conn, uint64_t steam_id, uint32_t& version)
{
    const std::string insert_sql =
        "INSERT IGNORE INTO player_inventory_version (steam_id, version) VALUES (" +
        std::to_string(steam_id) + ", 0)";
    if (!conn->Execute(insert_sql))
    {
        return false;
    }

    const std::string sql = "SELECT version FROM player_inventory_version WHERE steam_id = " +
                            std::to_string(steam_id) + " FOR UPDATE";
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
    version = row != nullptr && row[0] != nullptr ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
    mysql_free_result(result);
    return true;
}

bool SaveInventoryVersion(DBConnection* conn, uint64_t steam_id, uint32_t version)
{
    const std::string sql =
        "INSERT INTO player_inventory_version (steam_id, version) VALUES (" +
        std::to_string(steam_id) + ", " + std::to_string(version) +
        ") ON DUPLICATE KEY UPDATE version = VALUES(version)";
    return conn->Execute(sql);
}

MailRecord ReadMailRow(MYSQL_ROW row)
{
    MailRecord mail;
    mail.mail_id = row[0] ? row[0] : "";
    mail.sender = row[1] ? row[1] : "";
    mail.title = row[2] ? row[2] : "";
    mail.mail_type = row[3] ? static_cast<uint32_t>(std::stoul(row[3])) : 0;
    mail.created_at = row[4] ? std::stoull(row[4]) : 0;
    mail.expires_at = row[5] ? std::stoull(row[5]) : 0;
    mail.claimed = row[6] != nullptr && std::string(row[6]) == "1";
    mail.revoked = row[7] != nullptr && std::string(row[7]) == "1";
    return mail;
}

bool LoadAttachments(DBConnection* conn, MailRecord& mail)
{
    const std::string sql =
        "SELECT attachment_id, item_id, count, bound, container, season_id, expires_at, "
        "granted_instance_id FROM mail_attachment WHERE mail_id = " + Escape(conn, mail.mail_id) +
        " ORDER BY attachment_id";
    if (!conn->Query(sql))
    {
        return false;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return false;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        MailAttachmentRecord attachment;
        attachment.attachment_id = row[0] ? row[0] : "";
        attachment.item_id = row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 0;
        attachment.count = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
        attachment.bound = row[3] != nullptr && std::string(row[3]) == "1";
        attachment.container = row[4] ? static_cast<uint32_t>(std::stoul(row[4])) : 1;
        attachment.season_id = row[5] ? row[5] : "";
        attachment.expires_at = row[6] ? std::stoull(row[6]) : 0;
        attachment.granted_instance_id = row[7] ? row[7] : "";
        mail.attachments.push_back(attachment);
    }
    mysql_free_result(result);
    return true;
}
}

ConsumeResult MySqlItemRepository::Consume(const ConsumeRequest& request)
{
    ConsumeResult result;
    if (request.items.empty())
    {
        result.error_code = ErrorCode::INVALID_PARAMETER;
        return result;
    }

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!request.idempotency_key.empty())
    {
        std::string operation;
        std::string payload;
        if (ReadIdempotency(conn.get(), request.idempotency_key, operation, payload) &&
            operation == "consume")
        {
            result = ConsumeFromJson(payload);
            result.replayed = true;
            return result;
        }
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    uint32_t version = 0;
    if (!LockInventoryVersion(conn.get(), request.steam_id, version))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    result.inventory_version = version;

    if (request.expected_inventory_version != 0 && request.expected_inventory_version != version)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::VERSION_CONFLICT;
        return result;
    }

    struct LockedItem
    {
        std::string instance_id;
        uint32_t item_id = 0;
        uint32_t count = 0;
        uint32_t version = 0;
    };

    std::vector<LockedItem> locked;
    std::unordered_map<std::string, uint32_t> seen;
    for (const auto& entry : request.items)
    {
        if (entry.count == 0 || !seen.emplace(entry.instance_id, entry.count).second)
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::INVALID_PARAMETER;
            return result;
        }

        const std::string sql =
            "SELECT instance_id, item_id, count, version FROM item_instance WHERE steam_id = " +
            std::to_string(request.steam_id) + " AND instance_id = " + Escape(conn.get(), entry.instance_id) +
            " FOR UPDATE";
        if (!conn->Query(sql))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
        MYSQL_RES* query_result = conn->GetResult();
        if (query_result == nullptr)
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
        MYSQL_ROW row = mysql_fetch_row(query_result);
        LockedItem item;
        bool found = false;
        if (row != nullptr)
        {
            item.instance_id = row[0] ? row[0] : "";
            item.item_id = row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 0;
            item.count = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
            item.version = row[3] ? static_cast<uint32_t>(std::stoul(row[3])) : 0;
            found = true;
        }
        mysql_free_result(query_result);

        if (!found || item.item_id != entry.item_id)
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
            return result;
        }
        if (item.count < entry.count)
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::ITEMS_INSUFFICIENT;
            return result;
        }
        locked.push_back(item);
    }

    const uint32_t new_version = version + 1;
    const std::string reason = MySqlConsumeReasonName(request.reason);
    for (size_t i = 0; i < request.items.size(); ++i)
    {
        const auto& entry = request.items[i];
        const auto& item = locked[i];
        const uint32_t remaining = item.count - entry.count;
        std::ostringstream update;
        if (remaining == 0)
        {
            update << "DELETE FROM item_instance WHERE steam_id = " << request.steam_id
                   << " AND instance_id = " << Escape(conn.get(), entry.instance_id);
        }
        else
        {
            update << "UPDATE item_instance SET count = " << remaining
                   << ", version = " << (item.version + 1) << " WHERE steam_id = "
                   << request.steam_id << " AND instance_id = " << Escape(conn.get(), entry.instance_id);
        }
        if (!conn->Execute(update.str()))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }

        ItemInstanceRecord ledger_instance;
        ledger_instance.steam_id = request.steam_id;
        ledger_instance.instance_id = entry.instance_id;
        ledger_instance.item_id = entry.item_id;
        ledger_instance.version = item.version + 1;
        if (!InsertLedger(conn.get(), ledger_instance, -static_cast<int32_t>(entry.count), reason,
                          request.idempotency_key))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
    }

    if (!SaveInventoryVersion(conn.get(), request.steam_id, new_version))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.error_code = 0;
    result.inventory_version = new_version;
    result.result_sig =
        ItemSigner::ComputeConsumeSig(request.steam_id, request.reason, request.items, new_version);

    if (!request.idempotency_key.empty() &&
        !SaveIdempotency(conn.get(), request.idempotency_key, "consume", ConsumeToJson(result)))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    return result;
}

MailboxPage MySqlItemRepository::GetMailbox(uint64_t steam_id, uint32_t offset, uint32_t limit,
                                            bool include_expired)
{
    MailboxPage page;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return page;
    }

    const std::string where = " FROM item_mail WHERE steam_id = " + std::to_string(steam_id) +
                              (include_expired ? "" : " AND expires_at > " +
                                                          std::to_string(GetCurrentTimestamp()));

    if (conn->Query("SELECT COUNT(*)" + where))
    {
        MYSQL_RES* count_result = conn->GetResult();
        if (count_result != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(count_result);
            page.total = row != nullptr && row[0] != nullptr ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
            mysql_free_result(count_result);
        }
    }

    const uint32_t effective_limit = limit == 0 ? 50 : limit;
    const std::string sql =
        "SELECT mail_id, sender, title, mail_type, created_at, expires_at, claimed, revoked" + where +
        " ORDER BY created_at DESC, mail_id DESC LIMIT " + std::to_string(effective_limit) +
        " OFFSET " + std::to_string(offset);
    if (!conn->Query(sql))
    {
        return page;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return page;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        page.mails.push_back(ReadMailRow(row));
    }
    mysql_free_result(result);

    // 先读完结果集再查附件，避免同一连接上的嵌套查询打断游标
    for (auto& mail : page.mails)
    {
        LoadAttachments(conn.get(), mail);
    }
    return page;
}

ClaimResult MySqlItemRepository::ClaimMail(uint64_t steam_id, const std::string& mail_id,
                                           const std::string& idempotency_key)
{
    (void)idempotency_key;
    ClaimResult result;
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

    uint32_t inventory_version = 0;
    if (!LockInventoryVersion(conn.get(), steam_id, inventory_version))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const uint64_t now = GetCurrentTimestamp();
    std::string where = " WHERE steam_id = " + std::to_string(steam_id);
    if (mail_id.empty())
    {
        where += " AND claimed = 0 AND revoked = 0 AND expires_at > " + std::to_string(now) +
                 " ORDER BY created_at ASC FOR UPDATE";
    }
    else
    {
        where += " AND mail_id = " + Escape(conn.get(), mail_id) + " FOR UPDATE";
    }

    std::vector<MailRecord> mails;
    if (!conn->Query("SELECT mail_id, sender, title, mail_type, created_at, expires_at, claimed, revoked "
                "FROM item_mail" + where))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_RES* result_set = conn->GetResult();
    if (result_set == nullptr)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result_set)) != nullptr)
    {
        mails.push_back(ReadMailRow(row));
    }
    mysql_free_result(result_set);

    for (auto& mail : mails)
    {
        LoadAttachments(conn.get(), mail);
    }

    if (mails.empty())
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    for (const auto& mail : mails)
    {
        if (mail.revoked)
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::MAIL_REVOKED;
            return result;
        }
        if (mail.claimed)
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::MAIL_ALREADY_CLAIMED;
            return result;
        }
        if (!mail_id.empty() && mail.expires_at <= now)
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::MAIL_EXPIRED;
            return result;
        }
    }

    // 容量预检
    uint32_t consumable_slots = 0;
    uint32_t warehouse_slots = 0;
    uint32_t material_stacks = 0;
    std::unordered_map<uint32_t, uint32_t> material_free;
    if (conn->Query("SELECT item_id, count, container FROM item_instance WHERE steam_id = " +
                    std::to_string(steam_id) + " FOR UPDATE"))
    {
        MYSQL_RES* inventory_result = conn->GetResult();
        if (inventory_result != nullptr)
        {
            while ((row = mysql_fetch_row(inventory_result)) != nullptr)
            {
                const uint32_t item_id = row[0] ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
                const uint32_t count = row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 0;
                const uint32_t container = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
                if (container == ITEM_CONTAINER_MATERIAL)
                {
                    ++material_stacks;
                    material_free[item_id] +=
                        count >= ITEM_MATERIAL_STACK_LIMIT ? 0 : ITEM_MATERIAL_STACK_LIMIT - count;
                }
                else if (container == ITEM_CONTAINER_CONSUMABLE)
                {
                    ++consumable_slots;
                }
                else
                {
                    ++warehouse_slots;
                }
            }
            mysql_free_result(inventory_result);
        }
    }

    for (const auto& mail : mails)
    {
        for (const auto& attachment : mail.attachments)
        {
            if (attachment.container == ITEM_CONTAINER_MATERIAL)
            {
                uint32_t remaining = attachment.count;
                auto free_it = material_free.find(attachment.item_id);
                if (free_it != material_free.end() && free_it->second > 0)
                {
                    const uint32_t merged = std::min(free_it->second, remaining);
                    free_it->second -= merged;
                    remaining -= merged;
                }
                while (remaining > 0)
                {
                    const uint32_t stack = std::min(remaining, ITEM_MATERIAL_STACK_LIMIT);
                    remaining -= stack;
                    ++material_stacks;
                    material_free[attachment.item_id] += ITEM_MATERIAL_STACK_LIMIT - stack;
                }
            }
            else if (attachment.container == ITEM_CONTAINER_CONSUMABLE)
            {
                ++consumable_slots;
            }
            else
            {
                ++warehouse_slots;
            }
        }
    }

    if (consumable_slots > ITEM_CONSUMABLE_CAPACITY || warehouse_slots > ITEM_WAREHOUSE_CAPACITY ||
        material_stacks > ITEM_MATERIAL_CAPACITY)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::INVENTORY_CAPACITY_EXCEEDED;
        return result;
    }

    // 入包
    uint64_t sequence = 0;
    for (auto& mail : mails)
    {
        for (const auto& attachment : mail.attachments)
        {
            if (attachment.container == ITEM_CONTAINER_MATERIAL)
            {
                uint32_t remaining = attachment.count;
                if (conn->Query("SELECT instance_id, count, version FROM item_instance WHERE steam_id = " +
                                std::to_string(steam_id) + " AND container = " +
                                std::to_string(ITEM_CONTAINER_MATERIAL) + " AND item_id = " +
                                std::to_string(attachment.item_id) + " AND count < " +
                                std::to_string(ITEM_MATERIAL_STACK_LIMIT) +
                                " ORDER BY acquired_at ASC FOR UPDATE"))
                {
                    MYSQL_RES* stack_result = conn->GetResult();
                    std::vector<std::tuple<std::string, uint32_t, uint32_t>> stacks;
                    if (stack_result != nullptr)
                    {
                        while ((row = mysql_fetch_row(stack_result)) != nullptr)
                        {
                            stacks.emplace_back(row[0] ? row[0] : "",
                                                row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 0,
                                                row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0);
                        }
                        mysql_free_result(stack_result);
                    }

                    for (const auto& stack : stacks)
                    {
                        if (remaining == 0)
                        {
                            break;
                        }
                        const uint32_t current = std::get<1>(stack);
                        const uint32_t added = std::min(ITEM_MATERIAL_STACK_LIMIT - current, remaining);
                        if (added == 0)
                        {
                            continue;
                        }
                        std::ostringstream update;
                        update << "UPDATE item_instance SET count = " << (current + added)
                               << ", version = " << (std::get<2>(stack) + 1) << " WHERE instance_id = "
                               << Escape(conn.get(), std::get<0>(stack));
                        if (!conn->Execute(update.str()))
                        {
                            conn->Execute("ROLLBACK");
                            result.error_code = ErrorCode::DATABASE_ERROR;
                            return result;
                        }
                        ItemInstanceRecord ledger_instance;
                        ledger_instance.steam_id = steam_id;
                        ledger_instance.instance_id = std::get<0>(stack);
                        ledger_instance.item_id = attachment.item_id;
                        ledger_instance.version = std::get<2>(stack) + 1;
                        InsertLedger(conn.get(), ledger_instance, static_cast<int32_t>(added),
                                     "mail_claim", attachment.attachment_id);
                        result.granted_instance_ids.push_back(std::get<0>(stack));
                        result.total_item_count += added;
                        remaining -= added;
                    }
                }

                while (remaining > 0)
                {
                    const uint32_t stack = std::min(remaining, ITEM_MATERIAL_STACK_LIMIT);
                    const std::string drop_uid = "mail:" + mail.mail_id + ":" +
                                                 attachment.attachment_id + ":" +
                                                 std::to_string(sequence++);
                    ItemInstanceRecord record =
                        BuildInstance(steam_id, drop_uid, attachment.item_id, stack, attachment.bound,
                                      "mail", "");
                    record.container = ITEM_CONTAINER_MATERIAL;
                    record.season_id = attachment.season_id;
                    record.expires_at = attachment.expires_at;
                    if (!InsertInstance(conn.get(), record))
                    {
                        conn->Execute("ROLLBACK");
                        result.error_code = ErrorCode::DATABASE_ERROR;
                        return result;
                    }
                    InsertLedger(conn.get(), record, static_cast<int32_t>(stack), "mail_claim",
                                 attachment.attachment_id);
                    result.granted_instance_ids.push_back(record.instance_id);
                    result.total_item_count += stack;
                    remaining -= stack;
                }
            }
            else
            {
                const std::string drop_uid = "mail:" + mail.mail_id + ":" +
                                             attachment.attachment_id + ":" +
                                             std::to_string(sequence++);
                ItemInstanceRecord record =
                    BuildInstance(steam_id, drop_uid, attachment.item_id, attachment.count,
                                  attachment.bound, "mail", "");
                record.container = attachment.container;
                record.season_id = attachment.season_id;
                record.expires_at = attachment.expires_at;
                if (!InsertInstance(conn.get(), record))
                {
                    conn->Execute("ROLLBACK");
                    result.error_code = ErrorCode::DATABASE_ERROR;
                    return result;
                }
                InsertLedger(conn.get(), record, static_cast<int32_t>(attachment.count), "mail_claim",
                             attachment.attachment_id);
                result.granted_instance_ids.push_back(record.instance_id);
                result.total_item_count += attachment.count;
            }
        }

        const std::string update_mail =
            "UPDATE item_mail SET claimed = 1, claimed_at = " + std::to_string(now) +
            " WHERE mail_id = " + Escape(conn.get(), mail.mail_id);
        if (!conn->Execute(update_mail))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }

    }

    if (!SaveInventoryVersion(conn.get(), steam_id,
                              inventory_version + static_cast<uint32_t>(mails.size())))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    result.error_code = 0;
    return result;
}

RevokeResult MySqlItemRepository::RevokeMail(const RevokeRequest& request)
{
    RevokeResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!request.idempotency_key.empty())
    {
        std::string operation;
        std::string payload;
        if (ReadIdempotency(conn.get(), request.idempotency_key, operation, payload) &&
            operation == "mail_revoke")
        {
            Json json = Json::parse(payload, nullptr, false);
            if (!json.is_discarded())
            {
                result.error_code = json.value("error_code", 0);
                result.revoked = json.value("revoked", false);
                result.replayed = true;
                return result;
            }
        }
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const std::string sql =
        "SELECT claimed, revoked FROM item_mail WHERE mail_id = " + Escape(conn.get(), request.mail_id) +
        " AND steam_id = " + std::to_string(request.steam_id) + " FOR UPDATE";
    if (!conn->Query(sql))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_RES* query_result = conn->GetResult();
    if (query_result == nullptr)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_ROW row = mysql_fetch_row(query_result);
    bool found = false;
    bool claimed = false;
    bool revoked = false;
    if (row != nullptr)
    {
        claimed = row[0] != nullptr && std::string(row[0]) == "1";
        revoked = row[1] != nullptr && std::string(row[1]) == "1";
        found = true;
    }
    mysql_free_result(query_result);

    if (!found)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }
    if (claimed)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MAIL_ALREADY_CLAIMED;
        return result;
    }
    if (revoked)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::MAIL_REVOKED;
        return result;
    }

    if (!conn->Execute("UPDATE item_mail SET revoked = 1 WHERE mail_id = " +
                       Escape(conn.get(), request.mail_id)))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    ItemInstanceRecord audit;
    audit.steam_id = request.steam_id;
    audit.instance_id = "mail:" + request.mail_id;
    if (!InsertLedger(conn.get(), audit, 0, "mail_revoke", request.idempotency_key))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.error_code = 0;
    result.revoked = true;
    if (!request.idempotency_key.empty() &&
        !SaveIdempotency(conn.get(), request.idempotency_key, "mail_revoke", RevokeToJson(result)))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    return result;
}

std::vector<GateRecord> MySqlItemRepository::GetTowerGates(uint64_t steam_id,
                                                          const std::string& tower_id)
{
    std::vector<GateRecord> gates;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return gates;
    }

    const std::string sql =
        "SELECT tower_id, gate_id, required_fragments, current_fragments, unlocked, unlocked_at "
        "FROM tower_gate_unlock WHERE steam_id = " + std::to_string(steam_id) +
        " AND tower_id = " + Escape(conn.get(), tower_id) + " ORDER BY gate_id";
    if (!conn->Query(sql))
    {
        return gates;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return gates;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        GateRecord gate;
        gate.tower_id = row[0] ? row[0] : "";
        gate.gate_id = row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 0;
        gate.required_fragments = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
        gate.current_fragments = row[3] ? static_cast<uint32_t>(std::stoul(row[3])) : 0;
        gate.unlocked = row[4] != nullptr && std::string(row[4]) == "1";
        gate.unlocked_at = row[5] ? std::stoull(row[5]) : 0;
        gates.push_back(gate);
    }
    mysql_free_result(result);
    return gates;
}

UnlockGateResult MySqlItemRepository::UnlockTowerGate(const UnlockGateRequest& request)
{
    UnlockGateResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!request.idempotency_key.empty())
    {
        std::string operation;
        std::string payload;
        if (ReadIdempotency(conn.get(), request.idempotency_key, operation, payload) &&
            operation == "gate_unlock")
        {
            result = UnlockFromJson(payload);
            result.replayed = true;
            return result;
        }
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const std::string sql =
        "SELECT tower_id, gate_id, required_fragments, current_fragments, unlocked, unlocked_at "
        "FROM tower_gate_unlock WHERE steam_id = " + std::to_string(request.steam_id) +
        " AND tower_id = " + Escape(conn.get(), request.tower_id) +
        " AND gate_id = " + std::to_string(request.gate_id) + " FOR UPDATE";
    if (!conn->Query(sql))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_RES* query_result = conn->GetResult();
    if (query_result == nullptr)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_ROW row = mysql_fetch_row(query_result);
    bool found = false;
    GateRecord gate;
    if (row != nullptr)
    {
        gate.tower_id = row[0] ? row[0] : "";
        gate.gate_id = row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 0;
        gate.required_fragments = row[2] ? static_cast<uint32_t>(std::stoul(row[2])) : 0;
        gate.current_fragments = row[3] ? static_cast<uint32_t>(std::stoul(row[3])) : 0;
        gate.unlocked = row[4] != nullptr && std::string(row[4]) == "1";
        gate.unlocked_at = row[5] ? std::stoull(row[5]) : 0;
        found = true;
    }
    mysql_free_result(query_result);

    if (!found)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }
    if (gate.unlocked)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::GATE_ALREADY_UNLOCKED;
        result.gate = gate;
        return result;
    }
    if (request.collected_fragments != gate.current_fragments)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::GATE_SHARD_MISMATCH;
        result.gate = gate;
        return result;
    }
    if (gate.current_fragments < TOWER_GATE_REQUIRED_FRAGMENTS)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::GATE_SHARD_INSUFFICIENT;
        result.gate = gate;
        return result;
    }

    gate.current_fragments -= TOWER_GATE_REQUIRED_FRAGMENTS;
    gate.unlocked = true;
    gate.unlocked_at = GetCurrentTimestamp();

    const std::string update =
        "UPDATE tower_gate_unlock SET current_fragments = " + std::to_string(gate.current_fragments) +
        ", unlocked = 1, unlocked_at = " + std::to_string(gate.unlocked_at) +
        " WHERE steam_id = " + std::to_string(request.steam_id) +
        " AND tower_id = " + Escape(conn.get(), request.tower_id) +
        " AND gate_id = " + std::to_string(request.gate_id);
    if (!conn->Execute(update))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    ItemInstanceRecord audit;
    audit.steam_id = request.steam_id;
    audit.instance_id = "gate:" + request.tower_id + ":" + std::to_string(request.gate_id);
    if (!InsertLedger(conn.get(), audit, -static_cast<int32_t>(TOWER_GATE_REQUIRED_FRAGMENTS),
                      "gate_unlock", request.idempotency_key))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.error_code = 0;
    result.gate = gate;
    if (!request.idempotency_key.empty() &&
        !SaveIdempotency(conn.get(), request.idempotency_key, "gate_unlock", UnlockToJson(result)))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    return result;
}

void MySqlItemRepository::CreateMail(const MailRecord& mail)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return;
    }

    const uint64_t now = GetCurrentTimestamp();
    const uint64_t expires_at =
        mail.expires_at == 0 ? (mail.created_at == 0 ? now : mail.created_at) + ITEM_MAIL_EXPIRE_SECONDS
                             : mail.expires_at;
    const uint64_t created_at = mail.created_at == 0 ? now : mail.created_at;

    if (!conn->Execute("START TRANSACTION"))
    {
        return;
    }

    std::ostringstream insert_mail;
    insert_mail << "INSERT INTO item_mail (mail_id, steam_id, sender, title, mail_type, claimed, revoked, "
                   "created_at, expires_at) VALUES ("
                << Escape(conn.get(), mail.mail_id) << ", " << mail.steam_id << ", "
                << Escape(conn.get(), mail.sender) << ", " << Escape(conn.get(), mail.title) << ", "
                << mail.mail_type << ", 0, 0, " << created_at << ", " << expires_at << ")";
    if (!conn->Execute(insert_mail.str()))
    {
        conn->Execute("ROLLBACK");
        return;
    }

    for (const auto& attachment : mail.attachments)
    {
        std::ostringstream insert_attachment;
        insert_attachment
            << "INSERT INTO mail_attachment (attachment_id, mail_id, item_id, count, bound, container, "
               "season_id, expires_at, created_at) VALUES ("
            << Escape(conn.get(), attachment.attachment_id) << ", "
            << Escape(conn.get(), mail.mail_id) << ", " << attachment.item_id << ", "
            << attachment.count << ", " << (attachment.bound ? 1 : 0) << ", " << attachment.container
            << ", " << Escape(conn.get(), attachment.season_id) << ", " << attachment.expires_at << ", "
            << now << ")";
        if (!conn->Execute(insert_attachment.str()))
        {
            conn->Execute("ROLLBACK");
            return;
        }
    }

    // 100 封上限：超出时把最旧可领取邮件置为已过期（顺延），新邮件保留
    while (true)
    {
        const std::string count_sql =
            "SELECT COUNT(*) FROM item_mail WHERE steam_id = " + std::to_string(mail.steam_id) +
            " AND claimed = 0 AND revoked = 0 AND expires_at > " + std::to_string(now);
        if (!conn->Query(count_sql))
        {
            break;
        }
        MYSQL_RES* count_result = conn->GetResult();
        uint32_t claimable = 0;
        if (count_result != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(count_result);
            claimable = row != nullptr && row[0] != nullptr ? static_cast<uint32_t>(std::stoul(row[0])) : 0;
            mysql_free_result(count_result);
        }
        if (claimable < ITEM_MAILBOX_CAPACITY)
        {
            break;
        }

        const std::string oldest_sql =
            "SELECT mail_id FROM item_mail WHERE steam_id = " + std::to_string(mail.steam_id) +
            " AND claimed = 0 AND revoked = 0 AND expires_at > " + std::to_string(now) +
            " ORDER BY created_at ASC LIMIT 1 FOR UPDATE";
        if (!conn->Query(oldest_sql))
        {
            break;
        }
        MYSQL_RES* oldest_result = conn->GetResult();
        std::string oldest;
        if (oldest_result != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(oldest_result);
            if (row != nullptr && row[0] != nullptr)
            {
                oldest = row[0];
            }
            mysql_free_result(oldest_result);
        }
        if (oldest.empty())
        {
            break;
        }
        if (!conn->Execute("UPDATE item_mail SET expires_at = " + std::to_string(now) +
                           " WHERE mail_id = " + Escape(conn.get(), oldest)))
        {
            break;
        }
    }

    conn->Execute("COMMIT");
}

GateRecord MySqlItemRepository::AddGateFragments(uint64_t steam_id, const std::string& tower_id,
                                                 uint32_t gate_id, uint32_t fragments)
{
    GateRecord gate;
    gate.tower_id = tower_id;
    gate.gate_id = gate_id;
    gate.required_fragments = TOWER_GATE_REQUIRED_FRAGMENTS;

    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return gate;
    }

    const uint64_t now = GetCurrentTimestamp();
    std::ostringstream upsert;
    upsert << "INSERT INTO tower_gate_unlock (steam_id, tower_id, gate_id, current_fragments, "
              "required_fragments, unlocked, unlocked_at, updated_at) VALUES ("
           << steam_id << ", " << Escape(conn.get(), tower_id) << ", " << gate_id << ", " << fragments
           << ", " << TOWER_GATE_REQUIRED_FRAGMENTS << ", 0, 0, " << now << ") "
           << "ON DUPLICATE KEY UPDATE current_fragments = current_fragments + VALUES(current_fragments), "
           << "updated_at = VALUES(updated_at)";
    if (!conn->Execute(upsert.str()))
    {
        return gate;
    }

    const std::string sql =
        "SELECT required_fragments, current_fragments, unlocked, unlocked_at FROM tower_gate_unlock "
        "WHERE steam_id = " + std::to_string(steam_id) + " AND tower_id = " + Escape(conn.get(), tower_id) +
        " AND gate_id = " + std::to_string(gate_id);
    if (!conn->Query(sql))
    {
        return gate;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return gate;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    if (row != nullptr)
    {
        gate.required_fragments = row[0] ? static_cast<uint32_t>(std::stoul(row[0])) : gate.required_fragments;
        gate.current_fragments = row[1] ? static_cast<uint32_t>(std::stoul(row[1])) : 0;
        gate.unlocked = row[2] != nullptr && std::string(row[2]) == "1";
        gate.unlocked_at = row[3] ? std::stoull(row[3]) : 0;
    }
    mysql_free_result(result);
    return gate;
}
