#include "InMemoryCosmeticRepository.h"

#include <algorithm>
#include <utility>

std::optional<CosmeticActionRecord> InMemoryCosmeticRepository::FindAction(
    const std::string& idempotency_key)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = actions_.find(idempotency_key);
    if (it == actions_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::optional<CosmeticActionRecord> InMemoryCosmeticRepository::FindRefund(
    uint64_t steam_id, const std::string& external_ref)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [key, record] : actions_)
    {
        if (record.action == COSMETIC_ACTION_REFUND && record.steam_id == steam_id &&
            record.external_ref == external_ref)
        {
            return record;
        }
    }
    return std::nullopt;
}

bool InMemoryCosmeticRepository::CreateGrant(const CosmeticActionRecord& action,
                                             const CosmeticInventoryRecord& inventory)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (actions_.count(action.idempotency_key) > 0)
    {
        return false;
    }

    actions_[action.idempotency_key] = action;
    inventory_[{action.steam_id, inventory.grant_id}] = inventory;
    return true;
}

bool InMemoryCosmeticRepository::ApplyStateChange(const CosmeticActionRecord& action,
                                                  int32_t new_state, uint64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (actions_.count(action.idempotency_key) > 0)
    {
        return false;
    }

    // 与迁移 009 的唯一键等价：同一退款单号只允许一笔退款
    if (action.action == COSMETIC_ACTION_REFUND)
    {
        for (const auto& [key, existing] : actions_)
        {
            (void)key;
            if (existing.action == COSMETIC_ACTION_REFUND &&
                existing.steam_id == action.steam_id &&
                existing.external_ref == action.external_ref)
            {
                return false;
            }
        }
    }

    auto it = inventory_.find({action.steam_id, action.grant_id});
    if (it == inventory_.end())
    {
        return false;
    }

    actions_[action.idempotency_key] = action;
    it->second.state = new_state;
    it->second.updated_at = now;
    return true;
}

std::optional<CosmeticInventoryRecord> InMemoryCosmeticRepository::FindInventory(
    uint64_t steam_id, const std::string& grant_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = inventory_.find({steam_id, grant_id});
    if (it == inventory_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::vector<CosmeticInventoryRecord> InMemoryCosmeticRepository::ListInventory(
    uint64_t steam_id, uint32_t offset, uint32_t limit, uint32_t* total)
{
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<CosmeticInventoryRecord> all;
    for (const auto& [key, record] : inventory_)
    {
        if (key.first == steam_id)
        {
            all.push_back(record);
        }
    }
    std::sort(all.begin(), all.end(),
              [](const CosmeticInventoryRecord& lhs, const CosmeticInventoryRecord& rhs) {
                  if (lhs.acquired_at != rhs.acquired_at)
                  {
                      return lhs.acquired_at > rhs.acquired_at;
                  }
                  return lhs.grant_id > rhs.grant_id;
              });

    if (total != nullptr)
    {
        *total = static_cast<uint32_t>(all.size());
    }

    std::vector<CosmeticInventoryRecord> page;
    for (uint32_t index = offset; index < all.size() && index < offset + limit; ++index)
    {
        page.push_back(all[index]);
    }
    return page;
}

std::optional<CosmeticInventoryRecord> InMemoryCosmeticRepository::LatestOwned(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);

    std::optional<CosmeticInventoryRecord> latest;
    for (const auto& [key, record] : inventory_)
    {
        if (key.first != steam_id || record.state != COSMETIC_STATE_OWNED)
        {
            continue;
        }
        if (!latest.has_value() || record.acquired_at > latest->acquired_at ||
            (record.acquired_at == latest->acquired_at && record.grant_id > latest->grant_id))
        {
            latest = record;
        }
    }
    return latest;
}

uint64_t InMemoryCosmeticRepository::LastSyncedAt(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = synced_at_.find(steam_id);
    if (it != synced_at_.end())
    {
        return it->second;
    }

    uint64_t latest = 0;
    for (const auto& [key, record] : inventory_)
    {
        if (key.first == steam_id)
        {
            latest = std::max(latest, record.last_synced_at);
        }
    }
    return latest;
}

std::vector<CosmeticInventoryRecord> InMemoryCosmeticRepository::ListAll(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<CosmeticInventoryRecord> all;
    for (const auto& [key, record] : inventory_)
    {
        if (key.first == steam_id)
        {
            all.push_back(record);
        }
    }
    std::sort(all.begin(), all.end(),
              [](const CosmeticInventoryRecord& lhs, const CosmeticInventoryRecord& rhs) {
                  return lhs.grant_id < rhs.grant_id;
              });
    return all;
}

std::vector<uint64_t> InMemoryCosmeticRepository::ListTrackedSteamIds(uint32_t limit)
{
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<uint64_t> ids;
    for (const auto& [key, record] : inventory_)
    {
        (void)record;
        if (ids.empty() || ids.back() != key.first)
        {
            ids.push_back(key.first);
        }
        if (ids.size() >= limit)
        {
            break;
        }
    }
    return ids;
}

bool InMemoryCosmeticRepository::UpsertSteamItem(uint64_t steam_id,
                                                 const CosmeticInventoryRecord& record,
                                                 uint64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);

    for (auto& [key, existing] : inventory_)
    {
        if (key.first != steam_id)
        {
            continue;
        }
        if (key.second == record.grant_id ||
            (record.steam_item_id != 0 && existing.steam_item_id == record.steam_item_id))
        {
            existing.cosmetic_id = record.cosmetic_id;
            existing.steam_item_id = record.steam_item_id;
            existing.state = COSMETIC_STATE_OWNED;
            existing.updated_at = now;
            existing.last_synced_at = now;
            return false;
        }
    }

    inventory_[{steam_id, record.grant_id}] = record;
    return true;
}

bool InMemoryCosmeticRepository::MarkRevoked(uint64_t steam_id, const std::string& grant_id,
                                             uint64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = inventory_.find({steam_id, grant_id});
    if (it == inventory_.end() || it->second.state == COSMETIC_STATE_REVOKED)
    {
        return false;
    }
    it->second.state = COSMETIC_STATE_REVOKED;
    it->second.updated_at = now;
    return true;
}

bool InMemoryCosmeticRepository::TouchSyncedAt(uint64_t steam_id, uint64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);

    synced_at_[steam_id] = now;
    for (auto& [key, record] : inventory_)
    {
        if (key.first == steam_id)
        {
            record.last_synced_at = now;
        }
    }
    return true;
}

bool InMemoryCosmeticRepository::RecordMarketChange(uint64_t steam_id,
                                                    const MarketChangeRecord& change,
                                                    uint64_t window_start, uint64_t window_end,
                                                    uint64_t now)
{
    (void)window_start;
    (void)window_end;
    (void)now;

    std::lock_guard<std::mutex> lock(mutex_);
    return market_changes_.insert({steam_id, change.steam_item_id, change.changed_at}).second;
}

std::vector<CosmeticBackfillCandidate> InMemoryCosmeticRepository::ListPendingBackfill(
    uint32_t limit, uint64_t after_steam_id, const std::string& after_grant_id)
{
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<CosmeticBackfillCandidate> pending;
    for (const auto& [key, record] : inventory_)
    {
        if (record.state != COSMETIC_STATE_OWNED || record.steam_item_id != 0)
        {
            continue;
        }
        // keyset 分页：严格大于上一批最后一个 (steam_id, grant_id)
        if (key.first < after_steam_id ||
            (key.first == after_steam_id && key.second <= after_grant_id))
        {
            continue;
        }

        CosmeticBackfillCandidate candidate;
        candidate.steam_id = key.first;
        candidate.record = record;
        pending.push_back(std::move(candidate));
        if (pending.size() >= limit)
        {
            break;
        }
    }
    return pending;
}

bool InMemoryCosmeticRepository::BackfillSteamItem(uint64_t steam_id, const std::string& grant_id,
                                                   uint64_t steam_item_id, uint64_t now)
{
    if (steam_item_id == 0)
    {
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = inventory_.find({steam_id, grant_id});
    if (it == inventory_.end() || it->second.state != COSMETIC_STATE_OWNED ||
        it->second.steam_item_id != 0)
    {
        return false;
    }

    it->second.steam_item_id = steam_item_id;
    it->second.backfill_attempts += 1;
    it->second.last_backfill_at = now;
    it->second.last_backfill_error.clear();
    it->second.updated_at = now;
    return true;
}

bool InMemoryCosmeticRepository::RecordBackfillFailure(uint64_t steam_id,
                                                       const std::string& grant_id,
                                                       const std::string& error, uint64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = inventory_.find({steam_id, grant_id});
    if (it == inventory_.end())
    {
        return false;
    }

    it->second.backfill_attempts += 1;
    it->second.last_backfill_at = now;
    it->second.last_backfill_error = error.substr(0, 255);
    return true;
}
