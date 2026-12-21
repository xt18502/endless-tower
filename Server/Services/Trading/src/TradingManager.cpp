#include "TradingManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include <chrono>
#include <sstream>

TradingManager& TradingManager::Instance()
{
    static TradingManager instance;
    return instance;
}

bool TradingManager::Initialize()
{
    LOG_INFO("TradingManager initialized");
    return true;
}

void TradingManager::Shutdown()
{
    listings_.clear();
    LOG_INFO("TradingManager shutdown");
}

uint64_t TradingManager::CreateListing(uint64_t seller_id, uint32_t item_id, uint32_t price)
{
    if (price < min_trade_price_ || price > max_trade_price_)
    {
        return 0;
    }

    auto listing = std::make_shared<TradeListing>();
    listing->listing_id = next_listing_id_++;
    listing->seller_id = seller_id;
    listing->item_id = item_id;
    listing->price = price;
    listing->create_time = GetCurrentTimestamp();
    listing->expire_time = listing->create_time + (24ULL * 60 * 60);
    listing->status = TradeStatus::Active;

    listings_[listing->listing_id] = listing;

    auto db = DatabasePool::Instance().GetConnection();
    if (db)
    {
        std::ostringstream sql;
        sql << "INSERT INTO trade_listings (listing_id, seller_id, item_id, price, create_time, expire_time, status) VALUES ("
            << listing->listing_id << ", " << seller_id << ", " << item_id << ", " << price << ", "
            << listing->create_time << ", " << listing->expire_time << ", 0)";

        db->Execute(sql.str());
        DatabasePool::Instance().ReturnConnection(std::move(db));
    }

    return listing->listing_id;
}

bool TradingManager::CancelListing(uint64_t listing_id, uint64_t seller_id)
{
    auto it = listings_.find(listing_id);
    if (it == listings_.end())
        return false;

    if (it->second->seller_id != seller_id)
        return false;

    if (it->second->status != TradeStatus::Active)
        return false;

    it->second->status = TradeStatus::Cancelled;

    auto db = DatabasePool::Instance().GetConnection();
    if (db)
    {
        std::ostringstream sql;
        sql << "UPDATE trade_listings SET status = 2 WHERE listing_id = " << listing_id;
        db->Execute(sql.str());
        DatabasePool::Instance().ReturnConnection(std::move(db));
    }

    return true;
}

bool TradingManager::PurchaseItem(uint64_t listing_id, uint64_t buyer_id)
{
    auto it = listings_.find(listing_id);
    if (it == listings_.end())
        return false;

    if (it->second->status != TradeStatus::Active)
        return false;

    if (it->second->expire_time < GetCurrentTimestamp())
    {
        it->second->status = TradeStatus::Expired;
        return false;
    }

    if (it->second->seller_id == buyer_id)
        return false;

    it->second->status = TradeStatus::Completed;

    auto db = DatabasePool::Instance().GetConnection();
    if (db)
    {
        std::ostringstream sql;
        sql << "UPDATE trade_listings SET status = 1 WHERE listing_id = " << listing_id;
        db->Execute(sql.str());

        sql.str("");
        sql << "INSERT INTO trade_history (listing_id, seller_id, buyer_id, item_id, price, trade_time, tax) VALUES ("
            << listing_id << ", " << it->second->seller_id << ", " << buyer_id << ", " << it->second->item_id
            << ", " << it->second->price << ", " << GetCurrentTimestamp() << ", " << CalculateTax(it->second->price);
        db->Execute(sql.str());

        DatabasePool::Instance().ReturnConnection(std::move(db));
    }

    return true;
}

std::vector<std::shared_ptr<TradeListing>> TradingManager::GetActiveListings()
{
    std::vector<std::shared_ptr<TradeListing>> result;

    for (const auto& pair : listings_)
    {
        if (pair.second->status == TradeStatus::Active && pair.second->expire_time > GetCurrentTimestamp())
        {
            result.push_back(pair.second);
        }
    }

    return result;
}

std::vector<std::shared_ptr<TradeListing>> TradingManager::GetPlayerListings(uint64_t steam_id)
{
    std::vector<std::shared_ptr<TradeListing>> result;

    for (const auto& pair : listings_)
    {
        if (pair.second->seller_id == steam_id)
        {
            result.push_back(pair.second);
        }
    }

    return result;
}

bool TradingManager::IsItemTradeable(uint32_t item_id)
{
    return item_id >= 1000 && item_id < 2000;
}

uint32_t TradingManager::CalculateTax(uint32_t price)
{
    return (price * tax_rate_) / 100;
}
uint64_t TradingManager::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}
