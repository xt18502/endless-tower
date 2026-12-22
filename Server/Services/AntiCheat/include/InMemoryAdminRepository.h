#pragma once

#include "IAdminRepository.h"

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// 内存实现：进程内幂等记录与处罚事实，用于单元测试与无 MySQL 的降级运行
class InMemoryAdminRepository final : public IAdminRepository
{
public:
    const char* Name() const override { return "InMemory"; }

    std::optional<IdempotencyRecord> FindIdempotency(const std::string& service_account,
                                                     const std::string& key) override;
    void SaveIdempotency(const std::string& service_account, const std::string& key,
                         const std::string& rpc_name, const std::string& request_hash,
                         const std::string& response_blob, uint64_t created_at,
                         uint64_t expires_at) override;

    bool HasActivePunishment(uint64_t steam_id, uint32_t punishment_type, uint64_t now) override;
    bool IsKnownTarget(uint64_t steam_id) override;
    bool SavePunishment(const PunishmentRecord& record) override;
    void RevokePunishments(uint64_t steam_id) override;

private:
    struct StoredIdempotency
    {
        IdempotencyRecord record;
    };

    struct StoredPunishment
    {
        PunishmentRecord record;
        bool active = true;
    };

    std::mutex mutex_;
    std::unordered_map<std::string, StoredIdempotency> idempotency_;  // account|key
    std::vector<StoredPunishment> punishments_;
    std::unordered_map<uint64_t, bool> known_targets_;
};
