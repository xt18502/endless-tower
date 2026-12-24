#pragma once

#include <grpcpp/grpcpp.h>
#include <cstdint>
#include <string>
#include <map>

class ErrorCode
{
public:
    // 业务错误码（原 CommonDef.h 中的 ErrorCode 命名空间，收敛到本类避免命名冲突）
    static constexpr int32_t SUCCESS = 0;
    static constexpr int32_t FAILED = -1;
    static constexpr int32_t INVALID_PARAMETER = -2;
    static constexpr int32_t DATABASE_ERROR = -3;
    static constexpr int32_t REDIS_ERROR = -4;
    static constexpr int32_t RPC_ERROR = -5;
    static constexpr int32_t UNAUTHORIZED = -6;
    static constexpr int32_t SERVICE_UNAVAILABLE = -7;
    static constexpr int32_t INVALID_REQUEST = -8;
    static constexpr int32_t RESOURCE_NOT_FOUND = -9;
    static constexpr int32_t INSUFFICIENT_PERMISSIONS = -10;
    // ItemService V2 契约
    static constexpr int32_t CALLER_NOT_ALLOWED = -11;
    static constexpr int32_t SNAPSHOT_MISMATCH = -12;
    static constexpr int32_t DUPLICATE_DROP = -13;
    static constexpr int32_t VERSION_CONFLICT = -14;
    static constexpr int32_t ITEMS_INSUFFICIENT = -15;
    static constexpr int32_t ALREADY_ROLLED_BACK = -16;
    // ItemService V2 P0：邮件 / 塔门
    static constexpr int32_t MAIL_ALREADY_CLAIMED = -17;
    static constexpr int32_t MAIL_EXPIRED = -18;
    static constexpr int32_t INVENTORY_CAPACITY_EXCEEDED = -19;
    static constexpr int32_t MAIL_REVOKED = -20;
    static constexpr int32_t GATE_SHARD_MISMATCH = -21;
    static constexpr int32_t GATE_ALREADY_UNLOCKED = -22;
    static constexpr int32_t GATE_SHARD_INSUFFICIENT = -23;
    // 8003 匹配 / 拉黑
    static constexpr int32_t MATCH_GATE_NOT_OPEN = -24;
    static constexpr int32_t MATCH_FLOOR_EXCEEDED = -25;
    static constexpr int32_t MATCH_SEASON_NOT_OPEN = -26;
    static constexpr int32_t MATCH_FRIENDS_ONLY = -27;
    static constexpr int32_t MATCH_COOLDOWN = -28;
    static constexpr int32_t MATCH_RETRY_TOO_SOON = -29;
    static constexpr int32_t MATCH_TICKET_NOT_FOUND = -30;
    static constexpr int32_t MATCH_INVALID_STATE = -31;
    // 8008 举报 / 申诉
    static constexpr int32_t REPORT_EVIDENCE_INVALID = -32;
    static constexpr int32_t APPEAL_WINDOW_CLOSED = -33;
    static constexpr int32_t APPEAL_ALREADY_SUBMITTED = -34;
    // 8001 突破
    static constexpr int32_t BREAKTHROUGH_LEVEL_MISMATCH = -35;
    static constexpr int32_t BREAKTHROUGH_LIMIT_REACHED = -36;
    // 8004 使用道具
    static constexpr int32_t ITEM_NOT_USABLE = -37;
    // 8008 管理面
    static constexpr int32_t ADMIN_AUTH_FAILED = -38;
    static constexpr int32_t ADMIN_IP_NOT_ALLOWED = -39;
    static constexpr int32_t TICKET_NOT_FOUND = -40;
    static constexpr int32_t TICKET_STATE_CONFLICT = -41;
    static constexpr int32_t PUNISHMENT_CONFLICT = -42;
    static constexpr int32_t IDEMPOTENCY_CONFLICT = -43;
    // 8004 塔门归属
    static constexpr int32_t GATE_NOT_OWNED_BY_TOWER = -44;

    static std::string GetErrorMessage(int32_t error_code);
    static int32_t FromGrpcStatus(grpc::StatusCode code);

private:
    static std::map<int32_t, std::string> error_messages_;
};