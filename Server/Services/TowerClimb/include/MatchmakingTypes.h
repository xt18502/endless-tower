#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// 8003 匹配域领域模型（与 proto 解耦，便于 repository 抽象与单元测试）

// 票据状态：0=排队中 1=已匹配 2=已取消 3=已过期 4=已拒绝
inline constexpr uint32_t MATCH_TICKET_QUEUED = 0;
inline constexpr uint32_t MATCH_TICKET_MATCHED = 1;
inline constexpr uint32_t MATCH_TICKET_CANCELLED = 2;
inline constexpr uint32_t MATCH_TICKET_EXPIRED = 3;
inline constexpr uint32_t MATCH_TICKET_REJECTED = 4;

// 塔模式：0=固定塔 1=赛季塔 2=无限塔
inline constexpr uint32_t MATCH_MODE_FIXED = 0;
inline constexpr uint32_t MATCH_MODE_SEASON = 1;
inline constexpr uint32_t MATCH_MODE_INFINITE = 2;

inline constexpr uint32_t MATCH_PARTY_MAX = 4;
inline constexpr uint32_t MATCH_TICKET_TIMEOUT_SECONDS = 60;
inline constexpr uint32_t MATCH_RETRY_INTERVAL_SECONDS = 10;
inline constexpr uint32_t MATCH_CANCEL_COOLDOWN_SECONDS = 30;
inline constexpr uint32_t MATCH_CONFIRM_TIMEOUT_SECONDS = 30;

struct MatchTicketRecord
{
    std::string ticket_id;
    uint64_t steam_id = 0;
    std::string tower_id;
    uint32_t tower_floor = 0;
    uint32_t start_floor = 0;
    uint32_t mode = MATCH_MODE_FIXED;
    std::string party_id;
    uint32_t party_size = 1;
    uint32_t power_score = 0;
    std::vector<uint32_t> selected_tags;
    uint32_t status = MATCH_TICKET_QUEUED;
    std::string match_id;
    uint64_t created_at = 0;
    uint64_t expires_at = 0;
    uint64_t cancelled_at = 0;
};

struct MatchFoundRecord
{
    std::string match_id;
    std::string ticket_id;
    std::string tower_id;
    uint32_t tower_floor = 0;
    std::vector<uint64_t> steam_ids;
    uint32_t status = 0;  // 0=待确认 1=已接受 2=已拒绝
    std::string run_id;
    uint64_t created_at = 0;
    uint64_t confirm_deadline = 0;
};

struct BlockRecord
{
    uint64_t owner_steam_id = 0;
    uint64_t blocked_steam_id = 0;
    std::string reason;
    uint64_t created_at = 0;
};

struct CreateTicketParams
{
    uint64_t steam_id = 0;
    std::string tower_id;
    uint32_t tower_floor = 0;
    uint32_t start_floor = 0;
    uint32_t mode = MATCH_MODE_FIXED;
    std::string party_id;
    uint32_t party_size = 1;
    uint32_t power_score = 0;
    std::vector<uint32_t> selected_tags;
};

struct TicketResult
{
    int32_t error_code = 0;
    MatchTicketRecord ticket;
    MatchFoundRecord match;
    bool matched = false;
};

struct CancelTicketResult
{
    int32_t error_code = 0;
    uint64_t cooldown_until = 0;
};

struct RespondResult
{
    int32_t error_code = 0;
    MatchFoundRecord match;
    std::string run_id;
};

struct BlockResult
{
    int32_t error_code = 0;
    BlockRecord entry;
    bool already_blocked = false;
};

struct UnblockResult
{
    int32_t error_code = 0;
    bool removed = false;
};
