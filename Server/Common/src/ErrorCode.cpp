#include "ErrorCode.h"

#include <map>

namespace ErrorCode
{
namespace
{
    const std::map<int32_t, std::string>& GetErrorMessages()
    {
        static const std::map<int32_t, std::string> messages = {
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

            {COMBAT_PARAM_MISMATCH, "Combat params mismatch"},
            {COMBAT_IN_PROGRESS, "Combat already in progress"},
            {COMBAT_LAYOUT_MISMATCH, "Combat layout digest mismatch"},
            {COMBAT_DURATION_ABNORMAL, "Combat duration abnormal"},
            {COMBAT_DAMAGE_ABNORMAL, "Combat damage abnormal"},
            {COMBAT_ITEM_NOT_FROZEN, "Combat items not frozen"},
            {FLOOR_NOT_UNLOCKED, "Floor not unlocked"},
            {FLOOR_SEED_EXPIRED, "Floor seed expired"},
            {COMBAT_PENDING_REVIEW, "Combat pending anti-cheat review"},
            {SETTLEMENT_INVALID, "Settlement invalid"},

            {ITEM_BAG_NOT_FOUND, "Item bag not found"},
            {ITEM_INSUFFICIENT, "Insufficient items"},
            {ITEM_BAG_FULL, "Item bag full"},
            {ITEM_LOCKED, "Item instance locked"},
            {CURRENCY_INSUFFICIENT, "Insufficient currency"},
            {CURRENCY_VERSION_CONFLICT, "Currency version conflict"},
            {IDEMPOTENCY_KEY_CONFLICT, "Idempotency key conflict"},
            {ITEM_NOT_TRADABLE, "Item not tradable"},
            {SEASON_SETTLING, "Season settling"},
            {ITEM_NOT_OWNED, "Item not owned by player"},

            {SEASON_POINTS_LIMIT, "Season points limit reached"},
            {SEASON_CLAIM_INVALID, "Season reward claim invalid"},
            {SEASON_CLAIM_NOT_ALLOWED, "Season reward claim not allowed"},
        };
        return messages;
    }
} // namespace

std::string GetErrorMessage(int32_t error_code)
{
    const auto& messages = GetErrorMessages();
    auto it = messages.find(error_code);
    if (it != messages.end())
    {
        return it->second;
    }
    return "Unknown error";
}

int32_t FromGrpcStatus(grpc::StatusCode code)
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
} // namespace ErrorCode
