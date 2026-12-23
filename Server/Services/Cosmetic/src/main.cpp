#include "CosmeticBackfill.h"
#include "CosmeticRepositoryFactory.h"
#include "CosmeticServiceImpl.h"
#include "ISteamInventoryGateway.h"

#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ServiceRunner.h"

#include <string>

namespace
{
bool HasFlag(int argc, char** argv, const char* flag)
{
    for (int index = 1; index < argc; ++index)
    {
        if (std::string(argv[index]) == flag)
        {
            return true;
        }
    }
    return false;
}
}

int main(int argc, char** argv)
{
    ServiceRunner runner("CosmeticService");

    if (!runner.Initialize())
    {
        return 1;
    }

    // 子命令：补发早期发放缺失的 steam_item_id（清单 §8-3），跑完即退出
    if (HasFlag(argc, argv, "--backfill-steam-items"))
    {
        auto repository = CreateCosmeticRepository();
        UnavailableSteamInventoryGateway gateway;
        const auto report = RunSteamItemBackfill(*repository, gateway);
        LOG_INFO("Backfill summary: error_code={}, scanned={}, backfilled={}, failed={}, skipped={}",
                 report.error_code, report.scanned, report.backfilled, report.failed,
                 report.skipped);
        return report.error_code == ErrorCode::SUCCESS ? 0 : 2;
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
