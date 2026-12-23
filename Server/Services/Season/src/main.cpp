#include "SeasonCatalog.h"
#include "SeasonRepositoryFactory.h"
#include "SeasonServiceImpl.h"

#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("SeasonService");

    if (!runner.Initialize())
    {
        return 1;
    }

    auto catalog = std::make_shared<SeasonCatalog>(SeasonCatalog::LoadFromFile());
    auto repository = CreateSeasonRepository();

    if (!catalog->HasConfig())
    {
        LOG_ERROR("Season config is missing or has no current season: GetCurrentSeason/"
                  "GetSeasonTasks/CompleteTask/GetLeaderboard return SERVICE_UNAVAILABLE");
    }

    SeasonServiceImpl service(repository, catalog);
    runner.RegisterService(&service);

    return runner.Run();
}
