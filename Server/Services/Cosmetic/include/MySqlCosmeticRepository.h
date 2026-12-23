#pragma once

#include "ICosmeticRepository.h"

#include <string>

// MySQL 实现：cosmetic_inventory / cosmetic_grant / market_reconciliation 三张表，
// 由 DataLayer/MySQL/migrations/008_cosmetic_service.sql 创建。
class MySqlCosmeticRepository final : public ICosmeticRepository
{
public:
    const char* Name() const override { return "MySQL"; }

    std::optional<CosmeticActionRecord> FindAction(const std::string& idempotency_key) override;
    std::optional<CosmeticActionRecord> FindRefund(uint64_t steam_id,
                                                  const std::string& external_ref) override;
    bool CreateGrant(const CosmeticActionRecord& action,
                     const CosmeticInventoryRecord& inventory) override;
    bool ApplyStateChange(const CosmeticActionRecord& action, int32_t new_state,
                          uint64_t now) override;

    std::optional<CosmeticInventoryRecord> FindInventory(uint64_t steam_id,
                                                        const std::string& grant_id) override;
    std::vector<CosmeticInventoryRecord> ListInventory(uint64_t steam_id, uint32_t offset,
                                                      uint32_t limit, uint32_t* total) override;
    std::optional<CosmeticInventoryRecord> LatestOwned(uint64_t steam_id) override;
    uint64_t LastSyncedAt(uint64_t steam_id) override;
    std::vector<CosmeticInventoryRecord> ListAll(uint64_t steam_id) override;

    std::vector<uint64_t> ListTrackedSteamIds(uint32_t limit) override;
    bool UpsertSteamItem(uint64_t steam_id, const CosmeticInventoryRecord& record,
                         uint64_t now) override;
    bool MarkRevoked(uint64_t steam_id, const std::string& grant_id, uint64_t now) override;
    bool TouchSyncedAt(uint64_t steam_id, uint64_t now) override;

    bool RecordMarketChange(uint64_t steam_id, const MarketChangeRecord& change,
                            uint64_t window_start, uint64_t window_end, uint64_t now) override;

    std::vector<CosmeticBackfillCandidate> ListPendingBackfill(
        uint32_t limit, uint64_t after_steam_id, const std::string& after_grant_id) override;
    bool BackfillSteamItem(uint64_t steam_id, const std::string& grant_id,
                           uint64_t steam_item_id, uint64_t now) override;
    bool RecordBackfillFailure(uint64_t steam_id, const std::string& grant_id,
                               const std::string& error, uint64_t now) override;
};
