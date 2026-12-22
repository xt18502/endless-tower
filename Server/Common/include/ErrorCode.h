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

    static std::string GetErrorMessage(int32_t error_code);
    static int32_t FromGrpcStatus(grpc::StatusCode code);

private:
    static std::map<int32_t, std::string> error_messages_;
};