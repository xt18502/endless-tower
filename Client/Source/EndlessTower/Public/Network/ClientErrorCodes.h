#pragma once

#include "CoreMinimal.h"

/**
 * 客户端错误码口径。
 *
 * 取值必须与 Server/Common/include/CommonDef.h 的 ErrorCode 命名空间逐项一致：
 * 0 成功；负数为框架级失败；4001–4114 为业务码（口径见《概要设计文档（完整版）》3.11）。
 * 服务端调整错误码时本文件同步修改，客户端不得自造业务码。
 *
 * 注意：Server/Common/include/ErrorCode.h 负责 gRPC Status → 错误码的映射与英文日志文案，
 * 客户端不直连 gRPC，因此只对齐码值与语义；本文件的文案是面向玩家的中文提示。
 */
namespace ETErrorCode
{
    enum : int32
    {
        SUCCESS = 0,
        FAILED = -1,
        INVALID_PARAMETER = -2,
        DATABASE_ERROR = -3,
        REDIS_ERROR = -4,
        RPC_ERROR = -5,
        UNAUTHORIZED = -6,
        SERVICE_UNAVAILABLE = -7,
        INVALID_REQUEST = -8,
        RESOURCE_NOT_FOUND = -9,
        INSUFFICIENT_PERMISSIONS = -10,

        // 4000 段：战斗/爬塔链路（combat.proto、tower_climb.proto）
        COMBAT_PARAM_MISMATCH = 4001,
        COMBAT_IN_PROGRESS = 4002,
        COMBAT_LAYOUT_MISMATCH = 4003,
        COMBAT_DURATION_ABNORMAL = 4004,
        COMBAT_DAMAGE_ABNORMAL = 4005,
        COMBAT_ITEM_NOT_FROZEN = 4006,
        FLOOR_NOT_UNLOCKED = 4007,
        FLOOR_SEED_EXPIRED = 4008,
        COMBAT_PENDING_REVIEW = 4009,
        SETTLEMENT_INVALID = 4010,

        // 4100 段：道具服务（item.proto）及赛季重置被调方
        ITEM_BAG_NOT_FOUND = 4101,
        ITEM_INSUFFICIENT = 4102,
        ITEM_BAG_FULL = 4103,
        ITEM_LOCKED = 4104,
        CURRENCY_INSUFFICIENT = 4105,
        CURRENCY_VERSION_CONFLICT = 4106,
        IDEMPOTENCY_KEY_CONFLICT = 4107,
        ITEM_NOT_TRADABLE = 4108,
        SEASON_SETTLING = 4109,
        ITEM_NOT_OWNED = 4110,

        // 4111–4114：赛季服务（season.proto）
        SEASON_POINTS_LIMIT = 4111,
        SEASON_CLAIM_INVALID = 4113,
        SEASON_CLAIM_NOT_ALLOWED = 4114
    };

    /** 人类可读文案；未登记的错误码返回 "Unknown error (<code>)" */
    ENDLESSTOWER_API FString GetErrorMessage(int32 Code);

    ENDLESSTOWER_API bool IsSuccess(int32 Code);

    /** 业务错误（4000–39999，如 4101 道具不足），由下游服务在 payload 内 error_code 返回 */
    ENDLESSTOWER_API bool IsBusinessError(int32 Code);

    /** 网关错误（40000–50300，见 error 帧），客户端不重试同 id */
    ENDLESSTOWER_API bool IsGatewayError(int32 Code);
}

/**
 * 网关错误码（error 帧的 code 字段），口径见网关协议 §6.1 / gateway-protocol.md。
 * 与业务码区分：网关错误发生在路由/鉴权/限流层，业务码在 payload 内。
 */
namespace ETGatewayErrorCode
{
    enum : int32
    {
        BAD_REQUEST = 40000,
        UNAUTHORIZED = 40100,
        FORBIDDEN = 40300,
        NOT_FOUND = 40400,
        REPLAY_DETECTED = 40900,
        RATE_LIMITED = 42900,
        UPSTREAM_ERROR = 50200,
        SERVICE_UNAVAILABLE = 50300
    };

    ENDLESSTOWER_API FString GetErrorMessage(int32 Code);
}

/**
 * 仅客户端本地使用的错误码（不会出现在网关帧里）。
 * 用独立的 -11 与 CommonDef.h 的框架负数码区分，便于调用方区分「没开开关」和「网关不可用」。
 */
namespace ETClientErrorCode
{
    enum : int32
    {
        GATEWAY_DISABLED = -11
    };

    ENDLESSTOWER_API FString GetErrorMessage(int32 Code);
}
