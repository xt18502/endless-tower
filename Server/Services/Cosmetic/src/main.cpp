#include "CosmeticRepositoryFactory.h"
#include "CosmeticServiceImpl.h"
#include "ISteamInventoryGateway.h"

#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("CosmeticService");

    if (!runner.Initialize())
    {
        return 1;
    }

    auto repository = CreateCosmeticRepository();
    auto catalog = std::make_shared<CosmeticCatalog>(CosmeticCatalog::LoadFromFile());
    auto steam_gateway = std::make_shared<UnavailableSteamInventoryGateway>();

    if (catalog->Entries().empty())
    {
        LOG_WARN("Cosmetic catalog is empty: GetCosmeticCatalog serves no entries and "
                 "GrantCosmetic rejects unknown cosmetic_id");
    }
    LOG_WARN("Steam Inventory gateway is not configured: SyncInventory/ReconcileMarket return "
             "SERVICE_UNAVAILABLE, grants are recorded with steam_item_id=0 (pending backfill)");

    if (runner.InternalToken().empty())
    {
        LOG_ERROR("security.internal_token is empty: write RPCs (Grant/Revoke/Sync/Reconcile/"
                  "Refund) are rejected with CALLER_NOT_ALLOWED (fail closed)");
    }

    CosmeticServiceImpl service(repository, catalog, steam_gateway, runner.InternalToken());
    runner.RegisterService(&service);

    return runner.Run();
}
