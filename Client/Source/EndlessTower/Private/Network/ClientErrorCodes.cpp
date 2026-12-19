#include "Network/ClientErrorCodes.h"

namespace ETErrorCode
{
    FString GetErrorMessage(int32 Code)
    {
        switch (Code)
        {
        case SUCCESS: return TEXT("成功");
        case FAILED: return TEXT("失败");
        case INVALID_PARAMETER: return TEXT("参数无效");
        case DATABASE_ERROR: return TEXT("数据库错误");
        case REDIS_ERROR: return TEXT("缓存错误");
        case RPC_ERROR: return TEXT("服务间调用错误");
        case UNAUTHORIZED: return TEXT("未认证或会话失效");
        case SERVICE_UNAVAILABLE: return TEXT("服务不可用");
        case INVALID_REQUEST: return TEXT("请求不合法");
        case RESOURCE_NOT_FOUND: return TEXT("资源不存在");
        case INSUFFICIENT_PERMISSIONS: return TEXT("权限不足");
        case ETClientErrorCode::GATEWAY_DISABLED: return TEXT("网关传输层未启用（ENDLESTOWER_WITH_PROTOBUF=0）");

        case COMBAT_PARAM_MISMATCH: return TEXT("参数与下发不一致");
        case COMBAT_IN_PROGRESS: return TEXT("存在未结算战斗");
        case COMBAT_LAYOUT_MISMATCH: return TEXT("布局摘要不一致");
        case COMBAT_DURATION_ABNORMAL: return TEXT("战斗时长低于下限");
        case COMBAT_DAMAGE_ABNORMAL: return TEXT("伤害超上限");
        case COMBAT_ITEM_NOT_FROZEN: return TEXT("道具未冻结");
        case FLOOR_NOT_UNLOCKED: return TEXT("前置塔层未通关");
        case FLOOR_SEED_EXPIRED: return TEXT("种子或参数已失效");
        case COMBAT_PENDING_REVIEW: return TEXT("待反作弊复核");
        case SETTLEMENT_INVALID: return TEXT("结算凭据无效或未结算");

        case ITEM_BAG_NOT_FOUND: return TEXT("背包不存在");
        case ITEM_INSUFFICIENT: return TEXT("道具不足");
        case ITEM_BAG_FULL: return TEXT("背包已满");
        case ITEM_LOCKED: return TEXT("实例已锁定");
        case CURRENCY_INSUFFICIENT: return TEXT("货币不足");
        case CURRENCY_VERSION_CONFLICT: return TEXT("余额版本冲突");
        case IDEMPOTENCY_KEY_CONFLICT: return TEXT("幂等键参数不一致");
        case ITEM_NOT_TRADABLE: return TEXT("道具不可交易或绑定限制");
        case SEASON_SETTLING: return TEXT("赛季结算中");
        case ITEM_NOT_OWNED: return TEXT("实例不属于该玩家");

        case SEASON_POINTS_LIMIT: return TEXT("赛季积分已达上限");
        case SEASON_CLAIM_INVALID: return TEXT("奖励不存在或已过期");
        case SEASON_CLAIM_NOT_ALLOWED: return TEXT("不满足领取条件");

        default: return FString::Printf(TEXT("Unknown error (%d)"), Code);
        }
    }

    bool IsSuccess(int32 Code)
    {
        return Code == SUCCESS;
    }

    bool IsBusinessError(int32 Code)
    {
        return Code >= 4000 && Code < 40000;
    }

    bool IsGatewayError(int32 Code)
    {
        return Code >= 40000;
    }
}

namespace ETGatewayErrorCode
{
    FString GetErrorMessage(int32 Code)
    {
        switch (Code)
        {
        case BAD_REQUEST: return TEXT("请求不合法（JSON/base64/缺少必填字段）");
        case UNAUTHORIZED: return TEXT("未认证或票据校验失败");
        case FORBIDDEN: return TEXT("禁止访问（mock 票据被禁用）");
        case NOT_FOUND: return TEXT("服务未在网关路由表中");
        case REPLAY_DETECTED: return TEXT("重复的请求 id（防重放命中）");
        case RATE_LIMITED: return TEXT("请求过于频繁，请退避后换新 id 重试");
        case UPSTREAM_ERROR: return TEXT("下游服务返回错误");
        case SERVICE_UNAVAILABLE: return TEXT("下游服务响应超时或不可用");
        default: return FString::Printf(TEXT("Unknown gateway error (%d)"), Code);
        }
    }
}

namespace ETClientErrorCode
{
    FString GetErrorMessage(int32 Code)
    {
        switch (Code)
        {
        case GATEWAY_DISABLED: return TEXT("网关传输层未启用（编译开关 ENDLESTOWER_WITH_PROTOBUF=0）");
        default: return FString::Printf(TEXT("Unknown client error (%d)"), Code);
        }
    }
}
