#include "ErrorCode.h"
#include <map>

std::map<int32_t, std::string> ErrorCode::error_messages_ = {
    {SUCCESS, "Success"},
    {FAILED, "Operation failed"},
    {INVALID_PARAMETER, "Invalid parameter"},
    {DATABASE_ERROR, "Database error"},
    {REDIS_ERROR, "Redis error"},
    {RPC_ERROR, "RPC error"},
    {UNAUTHORIZED, "Unauthorized"},
    {SERVICE_UNAVAILABLE, "Service unavailable"},
    {INVALID_REQUEST, "Invalid request"},
    {RESOURCE_NOT_FOUND, "Resource not found"},
    {INSUFFICIENT_PERMISSIONS, "Insufficient permissions"},
    {CALLER_NOT_ALLOWED, "Caller not allowed"},
    {SNAPSHOT_MISMATCH, "Snapshot sha mismatch"},
    {DUPLICATE_DROP, "Duplicate drop_uid"},
    {VERSION_CONFLICT, "Version conflict"},
    {ITEMS_INSUFFICIENT, "Items insufficient"},
    {ALREADY_ROLLED_BACK, "Run already rolled back"},
    {MAIL_ALREADY_CLAIMED, "Mail already claimed"},
    {MAIL_EXPIRED, "Mail expired"},
    {INVENTORY_CAPACITY_EXCEEDED, "Inventory capacity exceeded"},
    {MAIL_REVOKED, "Mail revoked"},
    {GATE_SHARD_MISMATCH, "Tower gate shard count mismatch"},
    {GATE_ALREADY_UNLOCKED, "Tower gate already unlocked"},
    {GATE_SHARD_INSUFFICIENT, "Tower gate shards insufficient"},
    {MATCH_GATE_NOT_OPEN, "Tower gate not open"},
    {MATCH_FLOOR_EXCEEDED, "Start floor exceeds player upper bound"},
    {MATCH_SEASON_NOT_OPEN, "Season tower not open"},
    {MATCH_FRIENDS_ONLY, "Infinite tower only allows friend party"},
    {MATCH_COOLDOWN, "Matchmaking cancel cooldown"},
    {MATCH_RETRY_TOO_SOON, "Matchmaking retry too soon"},
    {MATCH_TICKET_NOT_FOUND, "Match ticket not found"},
    {MATCH_INVALID_STATE, "Match ticket state invalid"},
    {REPORT_EVIDENCE_INVALID, "Report evidence must be server-side DS event stream or battle log"},
    {APPEAL_WINDOW_CLOSED, "Appeal window closed"},
    {APPEAL_ALREADY_SUBMITTED, "Appeal already submitted"},
    {BREAKTHROUGH_LEVEL_MISMATCH, "Breakthrough level mismatch"},
    {BREAKTHROUGH_LIMIT_REACHED, "All breakthroughs completed"},
    {ITEM_NOT_USABLE, "Item is not usable"},
    {ADMIN_AUTH_FAILED, "Admin authentication failed"},
    {ADMIN_IP_NOT_ALLOWED, "Admin source IP is not allowed"},
    {TICKET_NOT_FOUND, "Report ticket not found"},
    {TICKET_STATE_CONFLICT, "Report ticket state conflict"},
    {PUNISHMENT_CONFLICT, "Punishment is still active"},
    {IDEMPOTENCY_CONFLICT, "Idempotency key reused with a different request"},
    {GATE_NOT_OWNED_BY_TOWER, "Tower gate does not belong to the specified tower"}
};

std::string ErrorCode::GetErrorMessage(int32_t error_code)
{
    auto it = error_messages_.find(error_code);
    if (it != error_messages_.end())
    {
        return it->second;
    }
    return "Unknown error";
}

int32_t ErrorCode::FromGrpcStatus(grpc::StatusCode code)
{
    switch (code)
    {
        case grpc::StatusCode::OK:
            return SUCCESS;
        case grpc::StatusCode::INVALID_ARGUMENT:
            return INVALID_PARAMETER;
        case grpc::StatusCode::NOT_FOUND:
            return RESOURCE_NOT_FOUND;
        case grpc::StatusCode::UNAUTHENTICATED:
            return UNAUTHORIZED;
        case grpc::StatusCode::PERMISSION_DENIED:
            return INSUFFICIENT_PERMISSIONS;
        case grpc::StatusCode::UNAVAILABLE:
            return SERVICE_UNAVAILABLE;
        default:
            return RPC_ERROR;
    }
}