#include "ISteamInventoryGateway.h"

#include <utility>

namespace
{
constexpr const char* kUnavailableReason = "Steam Inventory is not configured";
}

uint64_t UnavailableSteamInventoryGateway::AddItem(uint64_t steam_id,
                                                   const std::string& cosmetic_id,
                                                   const std::string& idempotency_key,
                                                   std::string* error)
{
    (void)steam_id;
    (void)cosmetic_id;
    (void)idempotency_key;
    if (error != nullptr)
    {
        *error = kUnavailableReason;
    }
    return 0;
}

bool UnavailableSteamInventoryGateway::RemoveItem(uint64_t steam_id, uint64_t steam_item_id,
                                                  std::string* error)
{
    (void)steam_id;
    (void)steam_item_id;
    if (error != nullptr)
    {
        *error = kUnavailableReason;
    }
    return false;
}

bool UnavailableSteamInventoryGateway::GetAllItems(uint64_t steam_id,
                                                   std::vector<SteamInventorySnapshot>* items,
                                                   std::string* error)
{
    (void)steam_id;
    (void)items;
    if (error != nullptr)
    {
        *error = kUnavailableReason;
    }
    return false;
}

bool UnavailableSteamInventoryGateway::GetMarketChanges(uint64_t steam_id, uint64_t window_start,
                                                        uint64_t window_end,
                                                        std::vector<MarketChangeRecord>* changes,
                                                        std::string* error)
{
    (void)steam_id;
    (void)window_start;
    (void)window_end;
    (void)changes;
    if (error != nullptr)
    {
        *error = kUnavailableReason;
    }
    return false;
}
