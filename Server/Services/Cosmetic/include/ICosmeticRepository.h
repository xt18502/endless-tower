#pragma once

#include "CosmeticTypes.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// 8006 持久化抽象：内存实现用于无库降级与单元测试，MySQL 实现见 MySqlCosmeticRepository
// （表结构见 DataLayer/MySQL/migrations/008_cosmetic_service.sql）。
// 所有写操作都必须幂等：幂等键冲突时返回 false，由业务层读回首次结果。
class ICosmeticRepository
{
public:
    virtual ~ICosmeticRepository() = default;

    virtual const char* Name() const = 0;

    // ---------- 幂等动作（grant/revoke/refund） ----------
    virtual std::optional<CosmeticActionRecord> FindAction(const std::string& idempotency_key) = 0;

    // 退款单号幂等：同一 (steam_id, external_ref) 只允许一笔退款（迁移 009 唯一约束）
    virtual std::optional<CosmeticActionRecord> FindRefund(uint64_t steam_id,
                                                          const std::string& external_ref) = 0;

    // 原子写：动作记录 + 首笔库存镜像；幂等键已存在或写入失败返回 false
    virtual bool CreateGrant(const CosmeticActionRecord& action,
                             const CosmeticInventoryRecord& inventory) = 0;

    // 原子写：动作记录 + 库存状态变更；幂等键已存在、库存不存在或写入失败返回 false
    virtual bool ApplyStateChange(const CosmeticActionRecord& action, int32_t new_state,
                                  uint64_t now) = 0;

    // ---------- 读 ----------
    virtual std::optional<CosmeticInventoryRecord> FindInventory(uint64_t steam_id,
                                                                const std::string& grant_id) = 0;
    virtual std::vector<CosmeticInventoryRecord> ListInventory(uint64_t steam_id, uint32_t offset,
                                                              uint32_t limit, uint32_t* total) = 0;
    virtual std::optional<CosmeticInventoryRecord> LatestOwned(uint64_t steam_id) = 0;
    virtual uint64_t LastSyncedAt(uint64_t steam_id) = 0;
    virtual std::vector<CosmeticInventoryRecord> ListAll(uint64_t steam_id) = 0;

    // ---------- 对账（Steam -> 本地镜像） ----------
    // batch 模式下按本地已知玩家取批次
    virtual std::vector<uint64_t> ListTrackedSteamIds(uint32_t limit) = 0;
    // 写入/回填 Steam 侧物品：返回 true 表示新增，false 表示已存在（或失败）
    virtual bool UpsertSteamItem(uint64_t steam_id, const CosmeticInventoryRecord& record,
                                 uint64_t now) = 0;
    virtual bool MarkRevoked(uint64_t steam_id, const std::string& grant_id, uint64_t now) = 0;
    virtual bool TouchSyncedAt(uint64_t steam_id, uint64_t now) = 0;

    // ---------- steam_item_id 补发（迁移 012） ----------
    // 扫描 state=OWNED 且 steam_item_id=0 的发放，按 (steam_id, grant_id) keyset 分页
    virtual std::vector<CosmeticBackfillCandidate> ListPendingBackfill(
        uint32_t limit, uint64_t after_steam_id, const std::string& after_grant_id) = 0;
    // 条件回填：仅当仍为 OWNED 且 steam_item_id=0 时写入（防并发重复回填）
    virtual bool BackfillSteamItem(uint64_t steam_id, const std::string& grant_id,
                                   uint64_t steam_item_id, uint64_t now) = 0;
    // 记录补发失败原因（落在库存行上，便于排查与重试）
    virtual bool RecordBackfillFailure(uint64_t steam_id, const std::string& grant_id,
                                       const std::string& error, uint64_t now) = 0;

    // 市场变化落账：同 (steam_id, steam_item_id, changed_at) 只记一次，
    // 返回 true 表示本次新记录
    virtual bool RecordMarketChange(uint64_t steam_id, const MarketChangeRecord& change,
                                    uint64_t window_start, uint64_t window_end, uint64_t now) = 0;
};
