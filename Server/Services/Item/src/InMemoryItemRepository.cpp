#include "InMemoryItemRepository.h"

#include "ItemSigner.h"
#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"

#include <algorithm>

InMemoryItemRepository::InMemoryItemRepository(uint32_t capacity)
    : capacity_(capacity)
{
}

ItemInstanceRecord InMemoryItemRepository::BuildInstance(uint64_t steam_id, const std::string& drop_uid,
                                                        uint32_t item_id, uint32_t count, bool bound,
                                                        const std::string& source, const std::string& run_id,
                                                        uint64_t now)
{
    ItemInstanceRecord record;
    record.instance_id = ItemSigner::ComputeInstanceId(steam_id, drop_uid);
    record.steam_id = steam_id;
    record.item_id = item_id;
    record.count = count;
    record.bound = bound;
    record.slot_index = -1;
    record.version = 1;
    record.acquired_at = now;
    record.source = source;
    record.run_id = run_id;
    record.drop_uid = drop_uid;
    return record;
}

void InMemoryItemRepository::AppendLedgerLocked(const ItemInstanceRecord& instance, int32_t delta,
                                               const std::string& reason,
                                               const std::string& idempotency_key)
{
    ItemLedgerRecord record;
    record.ledger_id = next_ledger_id_++;
    record.steam_id = instance.steam_id;
    record.instance_id = instance.instance_id;
    record.item_id = instance.item_id;
    record.delta = delta;
    record.reason = reason;
    record.run_id = instance.run_id;
    record.drop_uid = instance.drop_uid;
    record.idempotency_key = idempotency_key;
    record.version = instance.version;
    record.created_at = GetCurrentTimestamp();
    ledgers_[instance.steam_id].push_back(record);
}

std::vector<ItemInstanceRecord> InMemoryItemRepository::GetInventory(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ItemInstanceRecord> result;
    auto it = inventory_.find(steam_id);
    if (it == inventory_.end())
    {
        return result;
    }

    result.reserve(it->second.size());
    for (const auto& pair : it->second)
    {
        result.push_back(pair.second);
    }
    std::sort(result.begin(), result.end(), [](const ItemInstanceRecord& a, const ItemInstanceRecord& b) {
        if (a.acquired_at != b.acquired_at) return a.acquired_at < b.acquired_at;
        return a.instance_id < b.instance_id;
    });
    return result;
}

std::optional<ItemInstanceRecord> InMemoryItemRepository::GetInstance(uint64_t steam_id,
                                                                     const std::string& instance_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = inventory_.find(steam_id);
    if (it == inventory_.end())
    {
        return std::nullopt;
    }
    auto instance = it->second.find(instance_id);
    if (instance == it->second.end())
    {
        return std::nullopt;
    }
    return instance->second;
}

std::vector<ItemInstanceRecord> InMemoryItemRepository::GetLoadout(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ItemInstanceRecord> result;
    auto it = inventory_.find(steam_id);
    if (it == inventory_.end())
    {
        return result;
    }

    for (const auto& pair : it->second)
    {
        if (pair.second.slot_index >= 0)
        {
            result.push_back(pair.second);
        }
    }
    std::sort(result.begin(), result.end(), [](const ItemInstanceRecord& a, const ItemInstanceRecord& b) {
        return a.slot_index < b.slot_index;
    });
    return result;
}

std::optional<RunSnapshotRecord> InMemoryItemRepository::GetRunSnapshot(const std::string& run_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = snapshots_.find(run_id);
    if (it == snapshots_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

LedgerPage InMemoryItemRepository::GetLedger(uint64_t steam_id, uint32_t offset, uint32_t limit)
{
    std::lock_guard<std::mutex> lock(mutex_);
    LedgerPage page;
    auto it = ledgers_.find(steam_id);
    if (it == ledgers_.end())
    {
        return page;
    }

    const auto& entries = it->second;
    page.total = entries.size();
    if (offset >= entries.size() || limit == 0)
    {
        return page;
    }

    const size_t end = std::min<size_t>(entries.size(), static_cast<size_t>(offset) + limit);
    page.entries.assign(entries.begin() + offset, entries.begin() + end);
    return page;
}

CommitRunResult InMemoryItemRepository::CommitRun(const CommitRunRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return CommitRunLocked(request);
}

CommitRunResult InMemoryItemRepository::CommitRunLocked(const CommitRunRequest& request)
{
    CommitRunResult result;
    result.run_id = request.run_id;
    result.snapshot_sha = request.snapshot_sha;

    auto cached = idempotency_.find(request.idempotency_key);
    if (!request.idempotency_key.empty() && cached != idempotency_.end())
    {
        if (cached->second.kind != StoredOutcome::Kind::Commit)
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            return result;
        }
        result = cached->second.commit;
        result.replayed = true;
        return result;
    }

    for (const auto& drop : request.drops)
    {
        if (drop_index_.find(drop.drop_uid) != drop_index_.end())
        {
            result.error_code = ErrorCode::DUPLICATE_DROP;
            return result;
        }
    }

    auto existing_snapshot = snapshots_.find(request.run_id);
    if (existing_snapshot != snapshots_.end() && existing_snapshot->second.committed)
    {
        result.error_code = ErrorCode::DUPLICATE_DROP;
        return result;
    }

    const uint64_t now = GetCurrentTimestamp();
    auto& inventory = inventory_[request.steam_id];
    const size_t ledger_before = ledgers_[request.steam_id].size();

    std::vector<ItemInstanceRecord> created;
    uint32_t total_count = 0;

    for (const auto& drop : request.drops)
    {
        if (fault_ == FaultPoint::CommitAfterFirstInsert && !created.empty())
        {
            // 故障注入：模拟事务中途失败，撤销已写入的实例与流水
            for (const auto& record : created)
            {
                inventory.erase(record.instance_id);
                drop_index_.erase(record.drop_uid);
            }
            auto& ledger = ledgers_[request.steam_id];
            if (ledger.size() > ledger_before)
            {
                ledger.resize(ledger_before);
            }
            fault_ = FaultPoint::None;
            result.error_code = ErrorCode::FAILED;
            return result;
        }

        ItemInstanceRecord record = BuildInstance(request.steam_id, drop.drop_uid, drop.item_id,
                                                  drop.count, drop.bound, "run_drop",
                                                  request.run_id, now);
        created.push_back(record);
        inventory[record.instance_id] = record;
        drop_index_[record.drop_uid] = record.instance_id;
        AppendLedgerLocked(record, static_cast<int32_t>(drop.count), "run_commit",
                           request.idempotency_key);
        total_count += drop.count;
    }

    RunSnapshotRecord snapshot;
    snapshot.run_id = request.run_id;
    snapshot.steam_id = request.steam_id;
    snapshot.snapshot_sha = request.snapshot_sha;
    snapshot.drops = request.drops;
    snapshot.committed = true;
    snapshot.rolled_back = false;
    snapshot.created_at = now;
    snapshot.committed_at = now;

    for (const auto& record : created)
    {
        result.granted_instance_ids.push_back(record.instance_id);
    }
    result.snapshot_sha = request.snapshot_sha;
    result.result_sig = ItemSigner::ComputeResultSig(request.run_id, result.granted_instance_ids);
    result.total_item_count = total_count;
    result.error_code = ErrorCode::SUCCESS;

    snapshot.result_sig = result.result_sig;
    snapshots_[request.run_id] = snapshot;

    if (!request.idempotency_key.empty())
    {
        StoredOutcome outcome;
        outcome.kind = StoredOutcome::Kind::Commit;
        outcome.commit = result;
        idempotency_[request.idempotency_key] = outcome;
    }

    return result;
}

RollbackRunResult InMemoryItemRepository::RollbackRun(const RollbackRunRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);

    RollbackRunResult result;
    result.run_id = request.run_id;

    auto cached = idempotency_.find(request.idempotency_key);
    if (!request.idempotency_key.empty() && cached != idempotency_.end())
    {
        if (cached->second.kind != StoredOutcome::Kind::Rollback)
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            return result;
        }
        result = cached->second.rollback;
        result.replayed = true;
        return result;
    }

    auto snapshot_it = snapshots_.find(request.run_id);
    if (snapshot_it == snapshots_.end() || snapshot_it->second.steam_id != request.steam_id)
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    auto& snapshot = snapshot_it->second;
    if (snapshot.rolled_back)
    {
        result.error_code = ErrorCode::SUCCESS;
        result.replayed = true;
        return result;
    }

    if (fault_ == FaultPoint::RollbackBeforeApply)
    {
        fault_ = FaultPoint::None;
        result.error_code = ErrorCode::FAILED;
        return result;
    }

    auto inventory_it = inventory_.find(request.steam_id);
    if (inventory_it != inventory_.end())
    {
        auto& inventory = inventory_it->second;
        for (auto it = inventory.begin(); it != inventory.end();)
        {
            if (it->second.run_id == request.run_id)
            {
                AppendLedgerLocked(it->second, -static_cast<int32_t>(it->second.count),
                                   "run_rollback", request.idempotency_key);
                drop_index_.erase(it->second.drop_uid);
                result.removed_item_count += it->second.count;
                ++result.removed_instance_count;
                it = inventory.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    snapshot.rolled_back = true;
    result.error_code = ErrorCode::SUCCESS;

    if (!request.idempotency_key.empty())
    {
        StoredOutcome outcome;
        outcome.kind = StoredOutcome::Kind::Rollback;
        outcome.rollback = result;
        idempotency_[request.idempotency_key] = outcome;
    }

    return result;
}

GrantResult InMemoryItemRepository::GrantLocked(const GrantRequest& request,
                                               const std::string& drop_prefix,
                                               const std::string& reason)
{
    GrantResult result;

    auto cached = idempotency_.find(request.idempotency_key);
    if (!request.idempotency_key.empty() && cached != idempotency_.end())
    {
        if (cached->second.kind != StoredOutcome::Kind::Grant)
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            return result;
        }
        result = cached->second.grant;
        result.replayed = true;
        return result;
    }

    std::vector<std::string> drop_uids;
    drop_uids.reserve(request.items.size());
    for (size_t i = 0; i < request.items.size(); ++i)
    {
        drop_uids.push_back(drop_prefix + ":" + std::to_string(i));
    }

    for (const auto& drop_uid : drop_uids)
    {
        if (drop_index_.find(drop_uid) != drop_index_.end())
        {
            result.error_code = ErrorCode::DUPLICATE_DROP;
            return result;
        }
    }

    const uint64_t now = GetCurrentTimestamp();
    auto& inventory = inventory_[request.steam_id];
    const size_t ledger_before = ledgers_[request.steam_id].size();

    std::vector<ItemInstanceRecord> created;
    uint32_t total_count = 0;

    for (size_t i = 0; i < request.items.size(); ++i)
    {
        if (fault_ == FaultPoint::GrantAfterFirstInsert && !created.empty())
        {
            for (const auto& record : created)
            {
                inventory.erase(record.instance_id);
                drop_index_.erase(record.drop_uid);
            }
            auto& ledger = ledgers_[request.steam_id];
            if (ledger.size() > ledger_before)
            {
                ledger.resize(ledger_before);
            }
            fault_ = FaultPoint::None;
            result.error_code = ErrorCode::FAILED;
            return result;
        }

        const auto& item = request.items[i];
        ItemInstanceRecord record = BuildInstance(request.steam_id, drop_uids[i], item.item_id,
                                                  item.count, item.bound, request.source, "", now);
        created.push_back(record);
        inventory[record.instance_id] = record;
        drop_index_[record.drop_uid] = record.instance_id;
        AppendLedgerLocked(record, static_cast<int32_t>(item.count), reason,
                           request.idempotency_key);
        result.granted_instance_ids.push_back(record.instance_id);
        total_count += item.count;
    }

    result.total_item_count = total_count;
    result.error_code = ErrorCode::SUCCESS;

    if (!request.idempotency_key.empty())
    {
        StoredOutcome outcome;
        outcome.kind = StoredOutcome::Kind::Grant;
        outcome.grant = result;
        idempotency_[request.idempotency_key] = outcome;
    }

    return result;
}

GrantResult InMemoryItemRepository::GrantByMail(const GrantRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return GrantLocked(request, "mail:" + request.reference_id, "mail_grant");
}

GrantResult InMemoryItemRepository::AdminGrant(const GrantRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string reference = request.reference_id.empty() ? request.idempotency_key
                                                              : request.reference_id;
    return GrantLocked(request, "admin:" + reference, "admin_grant");
}

AdminRemoveResult InMemoryItemRepository::AdminRemove(const AdminRemoveRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);

    AdminRemoveResult result;

    auto cached = idempotency_.find(request.idempotency_key);
    if (!request.idempotency_key.empty() && cached != idempotency_.end())
    {
        if (cached->second.kind != StoredOutcome::Kind::AdminRemove)
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            return result;
        }
        result = cached->second.remove;
        result.replayed = true;
        return result;
    }

    auto inventory_it = inventory_.find(request.steam_id);
    if (inventory_it == inventory_.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    auto instance_it = inventory_it->second.find(request.instance_id);
    if (instance_it == inventory_it->second.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    if (request.expected_version != 0 && instance_it->second.version != request.expected_version)
    {
        result.error_code = ErrorCode::VERSION_CONFLICT;
        return result;
    }

    if (fault_ == FaultPoint::EquipBeforeApply)
    {
        fault_ = FaultPoint::None;
        result.error_code = ErrorCode::FAILED;
        return result;
    }

    ItemInstanceRecord record = instance_it->second;
    record.version += 1;
    AppendLedgerLocked(record, -static_cast<int32_t>(record.count), "admin_remove",
                       request.idempotency_key);
    drop_index_.erase(record.drop_uid);
    inventory_it->second.erase(instance_it);

    result.error_code = ErrorCode::SUCCESS;
    result.removed = true;

    if (!request.idempotency_key.empty())
    {
        StoredOutcome outcome;
        outcome.kind = StoredOutcome::Kind::AdminRemove;
        outcome.remove = result;
        idempotency_[request.idempotency_key] = outcome;
    }

    return result;
}

EquipResult InMemoryItemRepository::Equip(const EquipRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);

    EquipResult result;

    auto inventory_it = inventory_.find(request.steam_id);
    if (inventory_it == inventory_.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    auto instance_it = inventory_it->second.find(request.instance_id);
    if (instance_it == inventory_it->second.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    if (request.slot_index >= ITEM_EQUIP_SLOT_COUNT)
    {
        result.error_code = ErrorCode::INVALID_PARAMETER;
        return result;
    }

    if (instance_it->second.version != request.expected_version)
    {
        result.error_code = ErrorCode::VERSION_CONFLICT;
        return result;
    }

    if (fault_ == FaultPoint::EquipBeforeApply)
    {
        fault_ = FaultPoint::None;
        result.error_code = ErrorCode::FAILED;
        return result;
    }

    // 同槽位已被其他实例占用时，先卸下旧实例
    for (auto& pair : inventory_it->second)
    {
        if (pair.first == request.instance_id || pair.second.slot_index != static_cast<int32_t>(request.slot_index))
        {
            continue;
        }
        pair.second.slot_index = -1;
        pair.second.version += 1;
        AppendLedgerLocked(pair.second, 0, "unequip", "");
    }

    auto& instance = instance_it->second;
    instance.slot_index = static_cast<int32_t>(request.slot_index);
    instance.version += 1;
    AppendLedgerLocked(instance, 0, "equip", "");

    result.error_code = ErrorCode::SUCCESS;
    result.instance = instance;
    return result;
}

EquipResult InMemoryItemRepository::Unequip(const EquipRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);

    EquipResult result;

    auto inventory_it = inventory_.find(request.steam_id);
    if (inventory_it == inventory_.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    auto instance_it = inventory_it->second.find(request.instance_id);
    if (instance_it == inventory_it->second.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    if (instance_it->second.version != request.expected_version)
    {
        result.error_code = ErrorCode::VERSION_CONFLICT;
        return result;
    }

    auto& instance = instance_it->second;
    if (instance.slot_index >= 0)
    {
        instance.slot_index = -1;
        instance.version += 1;
        AppendLedgerLocked(instance, 0, "unequip", "");
    }

    result.error_code = ErrorCode::SUCCESS;
    result.instance = instance;
    return result;
}

void InMemoryItemRepository::InjectFault(FaultPoint point)
{
    std::lock_guard<std::mutex> lock(mutex_);
    fault_ = point;
}
