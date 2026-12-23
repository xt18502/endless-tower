#include "SteamRepositoryFactory.h"

#include "InMemorySteamRepository.h"
#include "MySqlSteamRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<ISteamRepository> CreateSteamRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Steam repository: MySQL");
        return std::make_shared<MySqlSteamRepository>();
    }

    LOG_WARN("MySQL unavailable, Steam uses in-memory repository "
             "(sessions/achievements/saves are not durable)");
    return std::make_shared<InMemorySteamRepository>();
}
