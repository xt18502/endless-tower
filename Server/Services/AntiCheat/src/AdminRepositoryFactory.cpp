#include "AdminRepositoryFactory.h"

#include "InMemoryAdminRepository.h"
#include "MySqlAdminRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<IAdminRepository> CreateAdminRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Admin repository: MySQL");
        return std::make_shared<MySqlAdminRepository>();
    }
    LOG_WARN("MySQL unavailable, admin repository uses in-memory (audit is not durable)");
    return std::make_shared<InMemoryAdminRepository>();
}
