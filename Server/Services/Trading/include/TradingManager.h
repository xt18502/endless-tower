#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// 挂单状态：trade_listings.status
enum TradeStatus : uint32_t
{
    kTradeActive = 0,
    kTradeSold = 1,
    kTradeCancelled = 2
};

// 托管状态：trade_escrow.escrow_state
enum EscrowState : uint32_t
{
    kEscrowHeld = 0,
    kEscrowSold = 1,
    kEscrowReturned = 2
};

struct TradeListingRow
{
    uint64_t listing_id = 0;
    uint64_t seller_id = 0;
    uint32_t item_id = 0;
    uint32_t price = 0;
    uint32_t status = 0;
    std::string instance_id;
    uint64_t create_time = 0;
    uint64_t expire_time = 0;
};

// 交易配置与纯计算辅助（白名单、稀有度税率、限额、挂单号）。
// 读写库的逻辑放在 TradingServiceImpl，便于和服务层的事务边界放在一起。
class TradingManager
{
public:
    static TradingManager& Instance();

    bool Initialize();
    void Shutdown();

    bool IsItemTradeable(uint32_t item_id) const;
    std::string RarityOf(uint32_t item_id) const;
    uint32_t TaxRateFor(uint32_t item_id) const;
    uint32_t CalculateTax(uint32_t item_id, uint32_t price) const;

    uint32_t MinPrice() const { return min_price_; }
    uint32_t MaxPrice() const { return max_price_; }
    uint32_t DailyLimit() const { return daily_listing_limit_; }
    uint32_t CooldownSeconds() const { return cooldown_seconds_; }
    uint32_t MaxActiveListings() const { return max_active_listings_; }
    uint32_t ListingTtlSeconds() const { return listing_ttl_seconds_; }

    uint64_t NextListingId();

private:
    TradingManager() = default;
    ~TradingManager() = default;
    TradingManager(const TradingManager&) = delete;
    TradingManager& operator=(const TradingManager&) = delete;

    std::vector<uint32_t> tradeable_items_;
    std::unordered_map<uint32_t, std::string> item_rarity_;
    std::unordered_map<std::string, uint32_t> tax_rates_;

    uint32_t min_price_ = 100;
    uint32_t max_price_ = 1000000;
    uint32_t daily_listing_limit_ = 10;
    uint32_t cooldown_seconds_ = 300;
    uint32_t max_active_listings_ = 5;
    uint32_t listing_ttl_seconds_ = 86400;
    uint32_t default_tax_rate_ = 10;

    std::atomic<uint64_t> sequence_{0};
};
