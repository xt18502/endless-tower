#pragma once

#include "IAdminRepository.h"

// MySQL 实现：admin_idempotency（007 迁移）+ 处罚事实表
// （violation_records / matchmaking_restriction / player_anti_cheat_status）
class MySqlAdminRepository final : public IAdminRepository
{
public:
    const char* Name() const override { return "MySQL"; }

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
};
