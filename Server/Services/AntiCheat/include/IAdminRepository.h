#pragma once

#include "AdminTypes.h"
#include "IReportRepository.h"

#include <cstdint>
#include <optional>
#include <string>

// 管理面持久化抽象：幂等记录（admin_idempotency）、处罚事实、处罚冲突检测。
// 工单状态读写仍走 IReportRepository（CAS 见 CompareAndSetStatus）。
class IAdminRepository
{
public:
    virtual ~IAdminRepository() = default;

    virtual const char* Name() const = 0;

    struct IdempotencyRecord
    {
        std::string request_hash;
        std::string response_blob;
    };

    struct PunishmentRecord
    {
        uint64_t punishment_id = 0;
        uint64_t steam_id = 0;
        uint32_t punishment_type = 0;
        uint64_t start_at = 0;
        uint64_t expires_at = 0;
        std::string reason;
    };

    virtual std::optional<IdempotencyRecord> FindIdempotency(const std::string& service_account,
                                                             const std::string& key) = 0;
    virtual void SaveIdempotency(const std::string& service_account, const std::string& key,
                                 const std::string& rpc_name, const std::string& request_hash,
                                 const std::string& response_blob, uint64_t created_at,
                                 uint64_t expires_at) = 0;

    // 同类型处罚生效期内不可叠加
    virtual bool HasActivePunishment(uint64_t steam_id, uint32_t punishment_type, uint64_t now) = 0;
    // 目标账号必须存在（player_anti_cheat_status）
    virtual bool IsKnownTarget(uint64_t steam_id) = 0;
    virtual bool SavePunishment(const PunishmentRecord& record) = 0;
    // OVERTURNED 联动撤销该玩家全部生效中的处罚
    virtual void RevokePunishments(uint64_t steam_id) = 0;
};
