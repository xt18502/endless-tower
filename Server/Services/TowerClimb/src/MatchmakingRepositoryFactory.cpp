#include "MatchmakingRepositoryFactory.h"

#include "InMemoryMatchmakingRepository.h"
#include "MySqlMatchmakingRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<IMatchmakingRepository> CreateMatchmakingRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Matchmaking repository: MySQL");
        return std::make_shared<MySqlMatchmakingRepository>();
    }

    LOG_WARN("MySQL unavailable, Matchmaking uses in-memory repository (queue is not durable)");
    return std::make_shared<InMemoryMatchmakingRepository>();
}
