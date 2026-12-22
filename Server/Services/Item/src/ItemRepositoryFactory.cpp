#include "ItemRepositoryFactory.h"

#include "InMemoryItemRepository.h"
#include "MySqlItemRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<IItemRepository> CreateItemRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("ItemService repository: MySQL");
        return std::make_shared<MySqlItemRepository>();
    }

    LOG_WARN("MySQL is unavailable, ItemService uses in-memory repository (data is not durable)");
    return std::make_shared<InMemoryItemRepository>();
}
