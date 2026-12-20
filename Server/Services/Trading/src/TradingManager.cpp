#include "TradingManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ConfigManager.h"
#include "../../../Common/include/TimeUtil.h"

#include <nlohmann/json.hpp>

TradingManager& TradingManager::Instance()
{
    static TradingManager instance;
    return instance;
}

bool TradingManager::Initialize()
{
    auto& config = ConfigManager::Instance();

    min_price_ = config.GetUint32("trading", "min_price", 100);
    max_price_ = config.GetUint32("trading", "max_price", 1000000);
    daily_listing_limit_ = config.GetUint32("trading", "daily_listing_limit", 10);
    cooldown_seconds_ = config.GetUint32("trading", "cooldown_seconds", 300);
    max_active_listings_ = config.GetUint32("trading", "max_active_listings", 5);
    listing_ttl_seconds_ = config.GetUint32("trading", "listing_ttl_seconds", 86400);

    tradeable_items_.clear();
    item_rarity_.clear();
    tax_rates_.clear();

    const Json tradeable = config.GetJson("trading", "tradeable_item_ids");
    if (tradeable.is_array())
    {
        for (const auto& item : tradeable)
        {
            if (item.is_number_unsigned() || item.is_number_integer())
            {
                tradeable_items_.push_back(item.get<uint32_t>());
            }
        }
    }
    if (tradeable_items_.empty())
    {
        LOG_WARN("trading.tradeable_item_ids 未配置，所有道具默认不可交易");
    }

    const Json rarity = config.GetJson("trading", "item_rarity");
    if (rarity.is_object())
    {
        for (auto it = rarity.begin(); it != rarity.end(); ++it)
        {
            if (!it.value().is_string()) continue;
            try
            {
                item_rarity_[static_cast<uint32_t>(std::stoul(it.key()))] = it.value().get<std::string>();
            }
            catch (const std::exception&)
            {
                LOG_WARN("trading.item_rarity 非法条目: {}", it.key());
            }
        }
    }

    const Json rates = config.GetJson("trading", "tax_rates");
    if (rates.is_object())
    {
        for (auto it = rates.begin(); it != rates.end(); ++it)
        {
            if (it.value().is_number_unsigned() || it.value().is_number_integer())
            {
                tax_rates_[it.key()] = it.value().get<uint32_t>();
            }
        }
    }
    if (tax_rates_.empty())
    {
        tax_rates_ = {{"common", 5}, {"rare", 8}, {"epic", 10}};
    }

    LOG_INFO("TradingManager initialized: tradeable={} tax_rates={} daily={} active={} cooldown={}s",
             tradeable_items_.size(), tax_rates_.size(), daily_listing_limit_, max_active_listings_,
             cooldown_seconds_);
    return true;
}

void TradingManager::Shutdown()
{
    tradeable_items_.clear();
    item_rarity_.clear();
    tax_rates_.clear();
    LOG_INFO("TradingManager shutdown");
}

bool TradingManager::IsItemTradeable(uint32_t item_id) const
{
    for (uint32_t id : tradeable_items_)
    {
        if (id == item_id) return true;
    }
    return false;
}

std::string TradingManager::RarityOf(uint32_t item_id) const
{
    const auto it = item_rarity_.find(item_id);
    return it != item_rarity_.end() ? it->second : std::string("common");
}

uint32_t TradingManager::TaxRateFor(uint32_t item_id) const
{
    const auto it = tax_rates_.find(RarityOf(item_id));
    return it != tax_rates_.end() ? it->second : default_tax_rate_;
}

uint32_t TradingManager::CalculateTax(uint32_t item_id, uint32_t price) const
{
    // 税费向下取整，避免出现小数铜币
    return static_cast<uint32_t>((static_cast<uint64_t>(price) * TaxRateFor(item_id)) / 100);
}

uint64_t TradingManager::NextListingId()
{
    // 毫秒时间戳左移 20 位 + 进程序列，保证单进程单调且跨重启不冲突
    const uint64_t stamp = TimeUtil::NowMillis() << 20;
    return stamp | (sequence_.fetch_add(1) & 0xFFFFF);
}
