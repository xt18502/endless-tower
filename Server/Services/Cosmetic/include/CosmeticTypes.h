#pragma once

#include <cstdint>
#include <string>
#include <vector>

// 8006 领域模型：与 proto 解耦，供 repository / 单元测试复用。
// 本地表只是 Steam 的镜像与审计，冲突时以 Steam 为准（见 cosmetic.proto 头注释）。

// 与 proto CosmeticState 对齐；本地只落 OWNED / REVOKED 两态
inline constexpr int32_t COSMETIC_STATE_UNSPECIFIED = 0;
inline constexpr int32_t COSMETIC_STATE_OWNED = 1;
inline constexpr int32_t COSMETIC_STATE_REVOKED = 2;

// 写操作类型：cosmetic_grant.action
inline constexpr const char* COSMETIC_ACTION_GRANT = "grant";
inline constexpr const char* COSMETIC_ACTION_REVOKE = "revoke";
inline constexpr const char* COSMETIC_ACTION_REFUND = "refund";

// 字段长度上限与 SQL 列宽一致，超长请求直接判 INVALID_PARAMETER，避免被静默截断
inline constexpr size_t COSMETIC_MAX_ID_LENGTH = 64;
inline constexpr size_t COSMETIC_MAX_KEY_LENGTH = 96;
inline constexpr size_t COSMETIC_MAX_REASON_LENGTH = 255;
inline constexpr size_t COSMETIC_MAX_EXTERNAL_REF_LENGTH = 128;

struct CosmeticCatalogEntryRecord
{
    std::string cosmetic_id;
    uint64_t itemdefid = 0;
    std::string name_key;
    std::string set_id;
    uint32_t rarity = 0;
    bool tradable = false;
    bool marketable = false;
    uint32_t content_version = 0;
};

// cosmetic_inventory：每笔发放一行，grant_id 是撤销/退款的主键
struct CosmeticInventoryRecord
{
    std::string grant_id;
    std::string cosmetic_id;
    uint64_t steam_item_id = 0;  // 0 = 尚未回填（Steam 发放未确认）
    int32_t state = COSMETIC_STATE_OWNED;
    uint64_t acquired_at = 0;
    uint64_t updated_at = 0;
    uint64_t last_synced_at = 0;
    // 补发（steam_item_id 回填）状态，迁移 012；失败原因可查
    uint32_t backfill_attempts = 0;
    uint64_t last_backfill_at = 0;
    std::string last_backfill_error;
};

// 补发扫描候选：库存行本身不带 steam_id（主键的一部分），扫描时一并带出
struct CosmeticBackfillCandidate
{
    uint64_t steam_id = 0;
    CosmeticInventoryRecord record;
};

// cosmetic_grant：写接口审计 + 幂等记录（幂等键唯一）
struct CosmeticActionRecord
{
    std::string idempotency_key;
    std::string action;  // grant / revoke / refund
    std::string grant_id;
    uint64_t steam_id = 0;
    std::string cosmetic_id;
    std::string run_id;
    std::string drop_uid;
    uint64_t steam_item_id = 0;
    int32_t state = COSMETIC_STATE_UNSPECIFIED;
    std::string reason;
    std::string external_ref;
    uint64_t created_at = 0;
};

// market_reconciliation：只记录变化后的持有人，不记录买卖双方，也不定价
struct MarketChangeRecord
{
    std::string cosmetic_id;
    uint64_t steam_item_id = 0;
    uint64_t owner_steam_id = 0;
    uint64_t changed_at = 0;
};
