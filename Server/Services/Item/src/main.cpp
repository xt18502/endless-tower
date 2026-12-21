#include "ItemServiceImpl.h"
#include "ItemRepositoryFactory.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("ItemService");

    if (!runner.Initialize())
    {
        return 1;
    }

    // 持久化通过 IItemRepository 抽象选择：MySQL 可用则用 MySQL，否则内存降级
    auto repository = CreateItemRepository();

    ItemServiceImpl item_service(repository, runner.InternalToken());
    runner.RegisterService(&item_service);

    return runner.Run();
}
