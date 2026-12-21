#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

enum class TradeStatus
{
    Active,
    Completed,
    Cancelled,
    Expired
};

struct TradeListing
{
    uint64_t listing_id;
    uint64_t seller_id;
    uint32_t item_id;
    uint32_t price;
    uint64_t create_time;
    uint64_t expire_time;
    TradeStatus status;
};

class TradingManager
{
public:
    static TradingManager& Instance();

    bool Initialize();
    void Shutdown();

    uint64_t CreateListing(uint64_t seller_id, uint32_t item_id, uint32_t price);
    bool CancelListing(uint64_t listing_id, uint64_t seller_id);
    bool PurchaseItem(uint64_t listing_id, uint64_t buyer_id);

    std::vector<std::shared_ptr<TradeListing>> GetActiveListings();
    std::vector<std::shared_ptr<TradeListing>> GetPlayerListings(uint64_t steam_id);

    bool IsItemTradeable(uint32_t item_id);
    uint32_t CalculateTax(uint32_t price);

private:
    TradingManager() = default;
    ~TradingManager() = default;
    TradingManager(const TradingManager&) = delete;
    TradingManager& operator=(const TradingManager&) = delete;

    std::unordered_map<uint64_t, std::shared_ptr<TradeListing>> listings_;
    uint64_t next_listing_id_ = 1;

    uint32_t min_trade_price_ = 100;
    uint32_t max_trade_price_ = 1000000;
    uint32_t tax_rate_ = 10;

    uint64_t GetCurrentTimestamp();
};