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
    GrantResult result;

    if (!request.idempotency_key.empty())
    {
        auto cached = idempotency_.find(request.idempotency_key);
        if (cached != idempotency_.end())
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
    }

    // 同一 mail_id 重复补发视为重放，不重复建邮件
    auto existing = mails_.find(request.reference_id);
    if (existing != mails_.end())
    {
        result.error_code = 0;
        result.mail_id = existing->first;
        result.attachment_count = static_cast<uint32_t>(existing->second.attachments.size());
        for (const auto& attachment : existing->second.attachments)
        {
            result.total_item_count += attachment.count;
        }
        result.replayed = true;
        if (!request.idempotency_key.empty())
        {
            StoredOutcome outcome;
            outcome.kind = StoredOutcome::Kind::Grant;
            outcome.grant = result;
            idempotency_[request.idempotency_key] = outcome;
        }
        return result;
    }

    MailRecord mail;
    mail.mail_id = request.reference_id;
    mail.steam_id = request.steam_id;
    mail.sender = request.source.empty() ? "system" : request.source;
    mail.title = "补发邮件";
    mail.mail_type = 2;  // 2=补发
    mail.created_at = GetCurrentTimestamp();
    // 30 天有效期从邮件创建起算
    mail.expires_at = mail.created_at + ITEM_MAIL_EXPIRE_SECONDS;

    uint64_t index = 0;
    for (const auto& item : request.items)
    {
        MailAttachmentRecord attachment;
        attachment.attachment_id = request.reference_id + "-att-" + std::to_string(index++);
        attachment.item_id = item.item_id;
        attachment.count = item.count;
        attachment.bound = item.bound;
        attachment.container =
            item.container == 0 ? ITEM_CONTAINER_WAREHOUSE : item.container;
        mail.attachments.push_back(attachment);
        result.total_item_count += item.count;
    }

    const MailRecord stored = StoreMailLocked(mail);
    result.error_code = 0;
    result.mail_id = stored.mail_id;
    result.attachment_count = static_cast<uint32_t>(stored.attachments.size());

    if (!request.idempotency_key.empty())
    {
        StoredOutcome outcome;
        outcome.kind = StoredOutcome::Kind::Grant;
        outcome.grant = result;
        idempotency_[request.idempotency_key] = outcome;
    }
    return result;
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

namespace
{
const char* ConsumeReasonName(int32_t reason)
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

}

ConsumeResult InMemoryItemRepository::Consume(const ConsumeRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    ConsumeResult result;

    if (!request.idempotency_key.empty())
    {
        auto cached = consume_idempotency_.find(request.idempotency_key);
        if (cached != consume_idempotency_.end())
        {
            result = cached->second;
            result.replayed = true;
            return result;
        }
    }

    const uint32_t current_version = inventory_versions_[request.steam_id];
    result.inventory_version = current_version;
    if (request.expected_inventory_version != 0 &&
        request.expected_inventory_version != current_version)
    {
        result.error_code = ErrorCode::VERSION_CONFLICT;
        return result;
    }

    auto inventory_it = inventory_.find(request.steam_id);
    if (inventory_it == inventory_.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }
    auto& inventory = inventory_it->second;

    // 整体预校验：任一实例不存在/不属于该 item_id/数量不足，则整单失败且不落任何改动
    std::unordered_map<std::string, uint32_t> requested;
    for (const auto& entry : request.items)
    {
        if (entry.count == 0)
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            return result;
        }
        if (!requested.emplace(entry.instance_id, entry.count).second)
        {
            result.error_code = ErrorCode::INVALID_PARAMETER;
            return result;
        }

        auto instance = inventory.find(entry.instance_id);
        if (instance == inventory.end() || instance->second.item_id != entry.item_id)
        {
            result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
            return result;
        }
        if (instance->second.count < entry.count)
        {
            result.error_code = ErrorCode::ITEMS_INSUFFICIENT;
            return result;
        }
    }

    if (request.items.empty())
    {
        result.error_code = ErrorCode::INVALID_PARAMETER;
        return result;
    }

    const uint32_t new_version = current_version + 1;
    const std::string reason = ConsumeReasonName(request.reason);
    for (const auto& entry : request.items)
    {
        auto instance = inventory.find(entry.instance_id);
        instance->second.count -= entry.count;
        instance->second.version += 1;
        AppendLedgerLocked(instance->second, -static_cast<int32_t>(entry.count), reason,
                           request.idempotency_key);
        if (instance->second.count == 0)
        {
            inventory.erase(instance);
        }
    }

    inventory_versions_[request.steam_id] = new_version;
    result.error_code = 0;
    result.inventory_version = new_version;
    result.result_sig =
        ItemSigner::ComputeConsumeSig(request.steam_id, request.reason, request.items, new_version);

    if (!request.idempotency_key.empty())
    {
        consume_idempotency_[request.idempotency_key] = result;
    }
    return result;
}

MailboxPage InMemoryItemRepository::GetMailbox(uint64_t steam_id, uint32_t offset, uint32_t limit,
                                               bool include_expired)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t now = GetCurrentTimestamp();

    MailboxPage page;
    std::vector<MailRecord> matched;
    for (const auto& entry : mails_)
    {
        if (entry.second.steam_id != steam_id)
        {
            continue;
        }
        if (!include_expired && entry.second.expires_at <= now)
        {
            continue;
        }
        matched.push_back(entry.second);
    }

    std::sort(matched.begin(), matched.end(), [](const MailRecord& a, const MailRecord& b) {
        if (a.created_at != b.created_at) return a.created_at > b.created_at;
        return a.mail_id > b.mail_id;
    });

    page.total = static_cast<uint32_t>(matched.size());
    const uint32_t effective_limit = limit == 0 ? 50 : limit;
    for (uint32_t i = offset; i < matched.size() && i < offset + effective_limit; ++i)
    {
        page.mails.push_back(matched[i]);
    }
    return page;
}

ClaimResult InMemoryItemRepository::ClaimMail(uint64_t steam_id, const std::string& mail_id,
                                              const std::string& idempotency_key)
{
    (void)idempotency_key;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t now = GetCurrentTimestamp();
    ClaimResult result;

    std::vector<std::string> targets;
    if (mail_id.empty())
    {
        for (const auto& entry : mails_)
        {
            if (entry.second.steam_id == steam_id && !entry.second.claimed &&
                !entry.second.revoked && entry.second.expires_at > now)
            {
                targets.push_back(entry.first);
            }
        }
        std::sort(targets.begin(), targets.end(), [this](const std::string& a, const std::string& b) {
            return mails_.at(a).created_at < mails_.at(b).created_at;
        });
    }
    else
    {
        auto mail = mails_.find(mail_id);
        if (mail == mails_.end() || mail->second.steam_id != steam_id)
        {
            result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
            return result;
        }
        targets.push_back(mail_id);
    }

    if (targets.empty())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    // 逐封状态校验，任一不满足整单不领
    for (const auto& id : targets)
    {
        const MailRecord& mail = mails_[id];
        if (mail.revoked)
        {
            result.error_code = ErrorCode::MAIL_REVOKED;
            return result;
        }
        if (mail.claimed)
        {
            result.error_code = ErrorCode::MAIL_ALREADY_CLAIMED;
            return result;
        }
        if (!mail_id.empty() && mail.expires_at <= now)
        {
            result.error_code = ErrorCode::MAIL_EXPIRED;
            return result;
        }
    }

    // 容量预检
    uint32_t consumable_slots = 0;
    uint32_t warehouse_slots = 0;
    uint32_t material_stacks = 0;
    std::unordered_map<uint32_t, uint32_t> material_free;
    auto inventory_it = inventory_.find(steam_id);
    if (inventory_it != inventory_.end())
    {
        for (const auto& entry : inventory_it->second)
        {
            if (entry.second.container == ITEM_CONTAINER_MATERIAL)
            {
                ++material_stacks;
                material_free[entry.second.item_id] +=
                    entry.second.count >= ITEM_MATERIAL_STACK_LIMIT
                        ? 0
                        : ITEM_MATERIAL_STACK_LIMIT - entry.second.count;
            }
            else if (entry.second.container == ITEM_CONTAINER_CONSUMABLE)
            {
                ++consumable_slots;
            }
            else
            {
                ++warehouse_slots;
            }
        }
    }

    for (const auto& id : targets)
    {
        for (const auto& attachment : mails_[id].attachments)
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
        result.error_code = ErrorCode::INVENTORY_CAPACITY_EXCEEDED;
        return result;
    }

    auto& inventory = inventory_[steam_id];
    uint64_t sequence = 0;
    for (const auto& id : targets)
    {
        MailRecord& mail = mails_[id];
        for (const auto& attachment : mail.attachments)
        {
            if (attachment.container == ITEM_CONTAINER_MATERIAL)
            {
                uint32_t remaining = attachment.count;
                // 先进已有材料堆，再按 999 拆新堆
                std::vector<std::string> merged_ids;
                for (auto& entry : inventory)
                {
                    if (remaining == 0)
                    {
                        break;
                    }
                    ItemInstanceRecord& stack = entry.second;
                    if (stack.container != ITEM_CONTAINER_MATERIAL ||
                        stack.item_id != attachment.item_id ||
                        stack.count >= ITEM_MATERIAL_STACK_LIMIT)
                    {
                        continue;
                    }
                    const uint32_t space = ITEM_MATERIAL_STACK_LIMIT - stack.count;
                    const uint32_t added = std::min(space, remaining);
                    stack.count += added;
                    stack.version += 1;
                    remaining -= added;
                    AppendLedgerLocked(stack, static_cast<int32_t>(added), "mail_claim",
                                       attachment.attachment_id);
                    result.granted_instance_ids.push_back(stack.instance_id);
                    result.total_item_count += added;
                }

                while (remaining > 0)
                {
                    const uint32_t stack = std::min(remaining, ITEM_MATERIAL_STACK_LIMIT);
                    const std::string drop_uid =
                        "mail:" + id + ":" + attachment.attachment_id + ":" + std::to_string(sequence++);
                    ItemInstanceRecord record = BuildInstance(
                        steam_id, drop_uid, attachment.item_id, stack, attachment.bound, "mail", "",
                        GetCurrentTimestamp());
                    record.container = ITEM_CONTAINER_MATERIAL;
                    record.season_id = attachment.season_id;
                    record.expires_at = attachment.expires_at;
                    inventory[record.instance_id] = record;
                    AppendLedgerLocked(record, static_cast<int32_t>(stack), "mail_claim",
                                       attachment.attachment_id);
                    result.granted_instance_ids.push_back(record.instance_id);
                    result.total_item_count += stack;
                    remaining -= stack;
                }
            }
            else
            {
                const std::string drop_uid =
                    "mail:" + id + ":" + attachment.attachment_id + ":" + std::to_string(sequence++);
                ItemInstanceRecord record = BuildInstance(steam_id, drop_uid, attachment.item_id,
                                                          attachment.count, attachment.bound, "mail", "",
                                                          GetCurrentTimestamp());
                record.container = attachment.container;
                record.season_id = attachment.season_id;
                record.expires_at = attachment.expires_at;
                inventory[record.instance_id] = record;
                AppendLedgerLocked(record, static_cast<int32_t>(attachment.count), "mail_claim",
                                   attachment.attachment_id);
                result.granted_instance_ids.push_back(record.instance_id);
                result.total_item_count += attachment.count;
            }
        }
        mail.claimed = true;
        inventory_versions_[steam_id] += 1;
    }

    result.error_code = 0;
    return result;
}

RevokeResult InMemoryItemRepository::RevokeMail(const RevokeRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    RevokeResult result;

    if (!request.idempotency_key.empty())
    {
        auto cached = revoke_idempotency_.find(request.idempotency_key);
        if (cached != revoke_idempotency_.end())
        {
            result = cached->second;
            result.replayed = true;
            return result;
        }
    }

    auto mail = mails_.find(request.mail_id);
    if (mail == mails_.end() || mail->second.steam_id != request.steam_id)
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }
    if (mail->second.claimed)
    {
        result.error_code = ErrorCode::MAIL_ALREADY_CLAIMED;
        return result;
    }
    if (mail->second.revoked)
    {
        result.error_code = ErrorCode::MAIL_REVOKED;
        return result;
    }

    mail->second.revoked = true;
    ItemInstanceRecord audit;
    audit.steam_id = request.steam_id;
    audit.instance_id = "mail:" + request.mail_id;
    audit.version = inventory_versions_[request.steam_id];
    AppendLedgerLocked(audit, 0, "mail_revoke", request.idempotency_key);

    result.error_code = 0;
    result.revoked = true;
    if (!request.idempotency_key.empty())
    {
        revoke_idempotency_[request.idempotency_key] = result;
    }
    return result;
}

std::vector<GateRecord> InMemoryItemRepository::GetTowerGates(uint64_t steam_id,
                                                             const std::string& tower_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<GateRecord> gates;
    for (const auto& entry : gates_)
    {
        if (entry.second.tower_id == tower_id &&
            entry.first.rfind(std::to_string(steam_id) + "|", 0) == 0)
        {
            gates.push_back(entry.second);
        }
    }
    std::sort(gates.begin(), gates.end(), [](const GateRecord& a, const GateRecord& b) {
        return a.gate_id < b.gate_id;
    });
    return gates;
}

UnlockGateResult InMemoryItemRepository::UnlockTowerGate(const UnlockGateRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    UnlockGateResult result;

    if (!request.idempotency_key.empty())
    {
        auto cached = unlock_idempotency_.find(request.idempotency_key);
        if (cached != unlock_idempotency_.end())
        {
            result = cached->second;
            result.replayed = true;
            return result;
        }
    }

    const std::string key = GateKey(request.steam_id, request.tower_id, request.gate_id);
    auto gate = gates_.find(key);
    if (gate == gates_.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }
    if (gate->second.unlocked)
    {
        result.error_code = ErrorCode::GATE_ALREADY_UNLOCKED;
        result.gate = gate->second;
        return result;
    }
    if (request.collected_fragments != gate->second.current_fragments)
    {
        result.error_code = ErrorCode::GATE_SHARD_MISMATCH;
        result.gate = gate->second;
        return result;
    }
    if (gate->second.current_fragments < TOWER_GATE_REQUIRED_FRAGMENTS)
    {
        result.error_code = ErrorCode::GATE_SHARD_INSUFFICIENT;
        result.gate = gate->second;
        return result;
    }

    gate->second.current_fragments -= TOWER_GATE_REQUIRED_FRAGMENTS;
    gate->second.unlocked = true;
    gate->second.unlocked_at = GetCurrentTimestamp();

    ItemInstanceRecord audit;
    audit.steam_id = request.steam_id;
    audit.instance_id = "gate:" + request.tower_id + ":" + std::to_string(request.gate_id);
    audit.version = inventory_versions_[request.steam_id];
    AppendLedgerLocked(audit, -static_cast<int32_t>(TOWER_GATE_REQUIRED_FRAGMENTS),
                       "gate_unlock", request.idempotency_key);

    result.error_code = 0;
    result.gate = gate->second;
    if (!request.idempotency_key.empty())
    {
        unlock_idempotency_[request.idempotency_key] = result;
    }
    return result;
}

void InMemoryItemRepository::CreateMail(const MailRecord& mail)
{
    std::lock_guard<std::mutex> lock(mutex_);
    StoreMailLocked(mail);
}

MailRecord InMemoryItemRepository::StoreMailLocked(const MailRecord& mail)
{
    const uint64_t now = GetCurrentTimestamp();

    MailRecord record = mail;
    if (record.created_at == 0)
    {
        record.created_at = now;
    }
    if (record.expires_at == 0)
    {
        record.expires_at = record.created_at + ITEM_MAIL_EXPIRE_SECONDS;
    }

    // 单账号上限 100 封：超出时把最旧的可领取邮件顺延（置为已过期），不静默丢弃新邮件
    uint32_t claimable = 0;
    for (const auto& entry : mails_)
    {
        if (entry.second.steam_id == record.steam_id && !entry.second.claimed &&
            !entry.second.revoked && entry.second.expires_at > now)
        {
            ++claimable;
        }
    }
    while (claimable >= ITEM_MAILBOX_CAPACITY)
    {
        std::string oldest;
        uint64_t oldest_at = UINT64_MAX;
        for (const auto& entry : mails_)
        {
            if (entry.second.steam_id == record.steam_id && !entry.second.claimed &&
                !entry.second.revoked && entry.second.expires_at > now &&
                entry.second.created_at < oldest_at)
            {
                oldest = entry.first;
                oldest_at = entry.second.created_at;
            }
        }
        if (oldest.empty())
        {
            break;
        }
        mails_[oldest].expires_at = now;
        --claimable;
    }

    mails_[record.mail_id] = record;
    return record;
}

GateRecord InMemoryItemRepository::AddGateFragments(uint64_t steam_id, const std::string& tower_id,
                                                   uint32_t gate_id, uint32_t fragments)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string key = GateKey(steam_id, tower_id, gate_id);
    GateRecord& gate = gates_[key];
    gate.tower_id = tower_id;
    gate.gate_id = gate_id;
    gate.required_fragments = TOWER_GATE_REQUIRED_FRAGMENTS;
    gate.current_fragments += fragments;
    return gate;
}
