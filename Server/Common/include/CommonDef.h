#pragma once

#include <string>
#include <cstdint>

constexpr const char* SERVICE_NAME = "EndlessTowerServer";
constexpr uint16_t SERVICE_VERSION = 100;

namespace ErrorCode
{
    constexpr int32_t SUCCESS = 0;
    constexpr int32_t FAILED = -1;
    constexpr int32_t INVALID_PARAMETER = -2;
    constexpr int32_t DATABASE_ERROR = -3;
    constexpr int32_t REDIS_ERROR = -4;
    constexpr int32_t RPC_ERROR = -5;
    constexpr int32_t UNAUTHORIZED = -6;
    constexpr int32_t SERVICE_UNAVAILABLE = -7;
    constexpr int32_t INVALID_REQUEST = -8;
    constexpr int32_t RESOURCE_NOT_FOUND = -9;
    constexpr int32_t INSUFFICIENT_PERMISSIONS = -10;

    // 业务错误码（口径见《概要设计文档（完整版）》3.11）
    // 4000 段：战斗/爬塔链路（combat.proto、tower_climb.proto）
    constexpr int32_t COMBAT_PARAM_MISMATCH = 4001;      // 参数与下发不一致
    constexpr int32_t COMBAT_IN_PROGRESS = 4002;         // 存在未结算战斗
    constexpr int32_t COMBAT_LAYOUT_MISMATCH = 4003;     // 布局摘要不一致
    constexpr int32_t COMBAT_DURATION_ABNORMAL = 4004;   // 时长低于下限
    constexpr int32_t COMBAT_DAMAGE_ABNORMAL = 4005;     // 伤害超上限
    constexpr int32_t COMBAT_ITEM_NOT_FROZEN = 4006;     // 道具未冻结
    constexpr int32_t FLOOR_NOT_UNLOCKED = 4007;         // 前置塔层未通关
    constexpr int32_t FLOOR_SEED_EXPIRED = 4008;         // 种子或参数已失效
    constexpr int32_t COMBAT_PENDING_REVIEW = 4009;      // 待反作弊复核
    constexpr int32_t SETTLEMENT_INVALID = 4010;         // 结算凭据无效或未结算

    // 4100 段：道具服务（item.proto）及赛季重置被调方
    constexpr int32_t ITEM_BAG_NOT_FOUND = 4101;         // 背包不存在
    constexpr int32_t ITEM_INSUFFICIENT = 4102;          // 道具不足
    constexpr int32_t ITEM_BAG_FULL = 4103;              // 背包已满
    constexpr int32_t ITEM_LOCKED = 4104;                // 实例已锁定
    constexpr int32_t CURRENCY_INSUFFICIENT = 4105;      // 货币不足
    constexpr int32_t CURRENCY_VERSION_CONFLICT = 4106;  // 余额版本冲突
    constexpr int32_t IDEMPOTENCY_KEY_CONFLICT = 4107;   // 幂等键参数不一致
    constexpr int32_t ITEM_NOT_TRADABLE = 4108;          // 道具不可交易或绑定限制
    constexpr int32_t SEASON_SETTLING = 4109;            // 赛季结算中
    constexpr int32_t ITEM_NOT_OWNED = 4110;             // 实例不属于该玩家

    // 4111-4114：赛季服务（season.proto）
    constexpr int32_t SEASON_POINTS_LIMIT = 4111;        // 赛季积分已达上限
    constexpr int32_t SEASON_CLAIM_INVALID = 4113;       // 奖励不存在或已过期
    constexpr int32_t SEASON_CLAIM_NOT_ALLOWED = 4114;   // 不满足领取条件

    // 4115-4117：技能共鸣（skill_resonance.proto）
    constexpr int32_t RESONANCE_CONDITION_NOT_MET = 4115;  // 不满足解锁条件
    constexpr int32_t RESONANCE_NOT_UNLOCKED = 4116;       // 共鸣未解锁
    constexpr int32_t RESONANCE_SLOT_FULL = 4117;          // 共鸣槽位已满或越界

    // 4118-4120：自由交易（trading.proto）
    constexpr int32_t TRADE_LIMIT_EXCEEDED = 4118;   // 超出每日/挂单/冷却限额
    constexpr int32_t TRADE_LISTING_INVALID = 4119;  // 挂单不存在、已售或已下架
    constexpr int32_t TRADE_ITEM_NOT_ALLOWED = 4120; // 不在可交易白名单
}

namespace ServicePort
{
    constexpr uint16_t GATEWAY = 8000;
    constexpr uint16_t CHARACTER_GROWTH = 8001;
    constexpr uint16_t SKILL_SYSTEM = 8002;
    constexpr uint16_t TOWER_CLIMB = 8003;
    constexpr uint16_t SKILL_RESONANCE = 8004;
    constexpr uint16_t SEASON = 8005;
    constexpr uint16_t TRADING = 8006;
    constexpr uint16_t STEAM = 8007;
    constexpr uint16_t ANTI_CHEAT = 8008;
    constexpr uint16_t ITEM = 8009;
}

#pragma pack(push, 1)
struct PlayerSession
{
    uint64_t steam_id;
    uint64_t session_id;
    uint32_t server_id;
    uint64_t login_time;
};
#pragma pack(pop)