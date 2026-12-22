#include "BreakthroughRepositoryFactory.h"

#include "InMemoryBreakthroughRepository.h"
#include "MySqlBreakthroughRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<IBreakthroughRepository> CreateBreakthroughRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Breakthrough repository: MySQL");
        return std::make_shared<MySqlBreakthroughRepository>();
    }

    LOG_WARN("MySQL unavailable, Breakthrough uses in-memory repository (progress is not durable)");
    return std::make_shared<InMemoryBreakthroughRepository>();
}
