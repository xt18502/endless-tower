#pragma once

#include "CosmeticTypes.h"

#include <cstdint>
#include <string>
#include <vector>

struct SteamInventorySnapshot
{
    std::string cosmetic_id;
    uint64_t steam_item_id = 0;
};

// Steam Inventory / 市场端口。仓库不含 Steamworks SDK，默认实现为“不可用”：
// 依赖 Steam 的 RPC 必须明确报 SERVICE_UNAVAILABLE，不得用本地数据冒充对账结果。
class ISteamInventoryGateway
{
public:
    virtual ~ISteamInventoryGateway() = default;

    virtual bool Available() const = 0;

    // 发放到 Steam Inventory；失败返回 0 并写 error
    virtual uint64_t AddItem(uint64_t steam_id, const std::string& cosmetic_id,
                             const std::string& idempotency_key, std::string* error) = 0;
    virtual bool RemoveItem(uint64_t steam_id, uint64_t steam_item_id, std::string* error) = 0;
    virtual bool GetAllItems(uint64_t steam_id, std::vector<SteamInventorySnapshot>* items,
                             std::string* error) = 0;
    virtual bool GetMarketChanges(uint64_t steam_id, uint64_t window_start, uint64_t window_end,
                                  std::vector<MarketChangeRecord>* changes, std::string* error) = 0;
};

// 未接入 Steamworks SDK 时的默认实现：一律不可用
class UnavailableSteamInventoryGateway final : public ISteamInventoryGateway
{
public:
    bool Available() const override { return false; }

    uint64_t AddItem(uint64_t steam_id, const std::string& cosmetic_id,
                     const std::string& idempotency_key, std::string* error) override;
    bool RemoveItem(uint64_t steam_id, uint64_t steam_item_id, std::string* error) override;
    bool GetAllItems(uint64_t steam_id, std::vector<SteamInventorySnapshot>* items,
                     std::string* error) override;
    bool GetMarketChanges(uint64_t steam_id, uint64_t window_start, uint64_t window_end,
                          std::vector<MarketChangeRecord>* changes, std::string* error) override;
};
