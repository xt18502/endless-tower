#pragma once

#include "ReportTypes.h"

#include <cstdint>
#include <string>

// 8008 管理面领域模型（契约见 Common/proto/anti_cheat.proto 与《8008 契约核对清单》）
//
// proto ReportTicketStatus 1..8 与库内 status 0..7 一一映射；
// 管理面错误码：ADMIN_AUTH_FAILED=-38、ADMIN_IP_NOT_ALLOWED=-39、TICKET_NOT_FOUND=-40、
// TICKET_STATE_CONFLICT=-41、PUNISHMENT_CONFLICT=-42、IDEMPOTENCY_CONFLICT=-43。

inline constexpr uint32_t ADMIN_PROTO_STATUS_UNSPECIFIED = 0;

inline constexpr uint32_t ADMIN_PUNISHMENT_WARNING = 1;
inline constexpr uint32_t ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN = 2;
inline constexpr uint32_t ADMIN_PUNISHMENT_ACCOUNT_BAN = 3;

inline constexpr uint64_t ADMIN_APPEAL_WINDOW_SECONDS = 7ULL * 86400ULL;

struct AdminLimits
{
    uint32_t cooldown_max_seconds = 7 * 86400;
    uint32_t idempotency_ttl_days = 90;
};

// proto 状态 -> 库内状态；非法值返回 0xFFFFFFFF
inline uint32_t ToDbStatus(uint32_t proto_status)
{
    switch (proto_status)
    {
        case 1: return REPORT_STATUS_PENDING;
        case 2: return REPORT_STATUS_REVIEWING;
        case 3: return REPORT_STATUS_CONFIRMED;
        case 4: return REPORT_STATUS_REJECTED;
        case 5: return REPORT_STATUS_APPEALING;
        case 6: return REPORT_STATUS_UPHELD;
        case 7: return REPORT_STATUS_OVERTURNED;
        case 8: return REPORT_STATUS_CLOSED;
        default: return 0xFFFFFFFFu;
    }
}

inline uint32_t ToProtoStatus(uint32_t db_status)
{
    switch (db_status)
    {
        case REPORT_STATUS_PENDING: return 1;
        case REPORT_STATUS_REVIEWING: return 2;
        case REPORT_STATUS_CONFIRMED: return 3;
        case REPORT_STATUS_REJECTED: return 4;
        case REPORT_STATUS_APPEALING: return 5;
        case REPORT_STATUS_UPHELD: return 6;
        case REPORT_STATUS_OVERTURNED: return 7;
        case REPORT_STATUS_CLOSED: return 8;
        default: return ADMIN_PROTO_STATUS_UNSPECIFIED;
    }
}

// 固定状态机：PENDING → IN_REVIEW → RESOLVED/REJECTED → APPEALING → UPHELD/OVERTURNED → CLOSED
inline bool IsAllowedStatusTransition(uint32_t db_from, uint32_t db_to)
{
    if (db_from == db_to)
    {
        return true;
    }
    switch (db_from)
    {
        case REPORT_STATUS_PENDING:
            return db_to == REPORT_STATUS_REVIEWING || db_to == REPORT_STATUS_CLOSED;
        case REPORT_STATUS_REVIEWING:
            return db_to == REPORT_STATUS_CONFIRMED || db_to == REPORT_STATUS_REJECTED ||
                   db_to == REPORT_STATUS_CLOSED;
        case REPORT_STATUS_CONFIRMED:
            return db_to == REPORT_STATUS_APPEALING || db_to == REPORT_STATUS_CLOSED;
        case REPORT_STATUS_APPEALING:
            return db_to == REPORT_STATUS_UPHELD || db_to == REPORT_STATUS_OVERTURNED ||
                   db_to == REPORT_STATUS_CLOSED;
        case REPORT_STATUS_REJECTED:
        case REPORT_STATUS_UPHELD:
        case REPORT_STATUS_OVERTURNED:
            return db_to == REPORT_STATUS_CLOSED;
        default:
            return false;  // CLOSED 为终态
    }
}

struct AdminStatusUpdateInput
{
    uint64_t report_id = 0;
    uint32_t new_status_db = 0;
    uint32_t expected_status_db = 0;  // 0 = 不校验
    uint64_t now = 0;
};

struct AdminStatusUpdateResult
{
    int32_t error_code = 0;
    uint64_t report_id = 0;
    uint32_t db_status = 0;
    uint64_t updated_at = 0;
    bool replayed = false;
};

struct AdminPunishmentInput
{
    uint64_t target_steam_id = 0;
    uint32_t punishment_type = 0;
    std::string reason;
    uint64_t source_report_id = 0;
    uint32_t duration_seconds = 0;
    uint64_t now = 0;
};

struct AdminPunishmentResult
{
    int32_t error_code = 0;
    uint64_t punishment_id = 0;
    uint64_t target_steam_id = 0;
    uint32_t punishment_type = 0;
    uint64_t expires_at = 0;
    uint64_t appeal_deadline = 0;
    bool replayed = false;
};

// 幂等请求摘要：FNV-1a 64，跨进程稳定，仅用于比对同 key 请求体是否一致
inline std::string AdminRequestHash(const std::string& canonical)
{
    uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char byte : canonical)
    {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    static const char* kHex = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i)
    {
        out[static_cast<size_t>(i)] = kHex[hash & 0xF];
        hash >>= 4;
    }
    return out;
}
