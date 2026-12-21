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

namespace
{
using Json = nlohmann::json;

constexpr const char* kInstanceColumns =
    "instance_id, steam_id, item_id, count, bound, slot_index, version, acquired_at, source, run_id, drop_uid";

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
        << Escape(conn, record.run_id) << ", " << Escape(conn, record.drop_uid) << ")";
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
    return GrantLocked(request, "mail:" + request.reference_id, "mail_grant");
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
