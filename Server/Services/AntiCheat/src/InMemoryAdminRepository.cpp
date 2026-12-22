#include "InMemoryAdminRepository.h"

namespace
{
std::string IdempotencyScope(const std::string& account, const std::string& key)
{
    return account + "|" + key;
}
}

std::optional<IAdminRepository::IdempotencyRecord> InMemoryAdminRepository::FindIdempotency(
    const std::string& service_account, const std::string& key)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = idempotency_.find(IdempotencyScope(service_account, key));
    if (it == idempotency_.end())
    {
        return std::nullopt;
    }
    return it->second.record;
}

void InMemoryAdminRepository::SaveIdempotency(const std::string& service_account,
                                              const std::string& key,
                                              const std::string& rpc_name,
                                              const std::string& request_hash,
                                              const std::string& response_blob, uint64_t created_at,
                                              uint64_t expires_at)
{
    (void)created_at;
    (void)expires_at;
    std::lock_guard<std::mutex> lock(mutex_);
    StoredIdempotency stored;
    stored.record.request_hash = request_hash;
    stored.record.response_blob = response_blob;
    idempotency_[IdempotencyScope(service_account, key)] = stored;
}

bool InMemoryAdminRepository::HasActivePunishment(uint64_t steam_id, uint32_t punishment_type,
                                                  uint64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& entry : punishments_)
    {
        if (!entry.active || entry.record.steam_id != steam_id ||
            entry.record.punishment_type != punishment_type)
        {
            continue;
        }
        if (entry.record.expires_at == 0 || entry.record.expires_at > now)
        {
            return true;
        }
    }
    return false;
}

bool InMemoryAdminRepository::IsKnownTarget(uint64_t steam_id)
{
    // 内存模式没有账号库：非 0 即视为已知账号
    return steam_id != 0;
}

bool InMemoryAdminRepository::SavePunishment(const PunishmentRecord& record)
{
    std::lock_guard<std::mutex> lock(mutex_);
    StoredPunishment stored;
    stored.record = record;
    punishments_.push_back(stored);
    known_targets_[record.steam_id] = true;
    return true;
}

void InMemoryAdminRepository::RevokePunishments(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& entry : punishments_)
    {
        if (entry.record.steam_id == steam_id)
        {
            entry.active = false;
        }
    }
}
