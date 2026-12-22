#include "SkillVariantRepositoryFactory.h"

#include "InMemorySkillVariantRepository.h"
#include "MySqlSkillVariantRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<ISkillVariantRepository> CreateSkillVariantRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Skill variant repository: MySQL");
        return std::make_shared<MySqlSkillVariantRepository>();
    }

    LOG_WARN("MySQL unavailable, Skill variant uses in-memory repository (unlocks are not durable)");
    return std::make_shared<InMemorySkillVariantRepository>();
}
