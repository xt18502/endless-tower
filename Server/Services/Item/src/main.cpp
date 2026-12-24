#include "ItemServiceImpl.h"
#include "ItemRepositoryFactory.h"
#include "TowerGateCatalog.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ServiceRunner.h"

#include <memory>

int main(int argc, char** argv)
{
    ServiceRunner runner("ItemService");

    if (!runner.Initialize())
    {
        return 1;
    }

    // 持久化通过 IItemRepository 抽象选择：MySQL 可用则用 MySQL，否则内存降级
    auto repository = CreateItemRepository();

    // 塔门归属：配置驱动（Config/tower_gate_map.json），缺失时按 fail-closed 拒绝所有解锁
    auto gate_catalog = std::make_shared<const TowerGateCatalog>(TowerGateCatalog::LoadFromFile());
    if (gate_catalog->Empty())
    {
        LOG_ERROR("Tower gate map is missing or empty: UnlockTowerGate rejects every request with "
                  "GATE_NOT_OWNED_BY_TOWER until Config/tower_gate_map.json is filled");
    }

    ItemServiceImpl item_service(repository, runner.InternalToken(), gate_catalog);
    runner.RegisterService(&item_service);

    return runner.Run();
}
