#include "ReportRepositoryFactory.h"

#include "InMemoryReportRepository.h"
#include "MySqlReportRepository.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

std::shared_ptr<IReportRepository> CreateReportRepository()
{
    if (DatabasePool::Instance().IsInitialized())
    {
        LOG_INFO("Report repository: MySQL");
        return std::make_shared<MySqlReportRepository>();
    }

    LOG_WARN("MySQL unavailable, Report uses in-memory repository (tickets are not durable)");
    return std::make_shared<InMemoryReportRepository>();
}
