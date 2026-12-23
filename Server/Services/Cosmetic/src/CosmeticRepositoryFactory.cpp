#include "CosmeticRepositoryFactory.h"

#include "InMemoryCosmeticRepository.h"
#include "MySqlCosmeticRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<ICosmeticRepository> CreateCosmeticRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Cosmetic repository: MySQL");
        return std::make_shared<MySqlCosmeticRepository>();
    }

    LOG_WARN("MySQL unavailable, Cosmetic uses in-memory repository "
             "(grants/revokes are not durable)");
    return std::make_shared<InMemoryCosmeticRepository>();
}
