#include "SeasonRepositoryFactory.h"

#include "InMemorySeasonRepository.h"
#include "MySqlSeasonRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<ISeasonRepository> CreateSeasonRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Season repository: MySQL");
        return std::make_shared<MySqlSeasonRepository>();
    }

    LOG_WARN("MySQL unavailable, Season uses in-memory repository "
             "(task claims are not durable)");
    return std::make_shared<InMemorySeasonRepository>();
}
