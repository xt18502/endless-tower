#include "SeasonServiceImpl.h"
#include "SeasonManager.h"
#include "LeaderboardManager.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("SeasonService");

    if (!runner.Initialize())
    {
        return 1;
    }

    SeasonManager::Instance().Initialize();
    LeaderboardManager::Instance().Initialize();

    SeasonServiceImpl service;
    runner.RegisterService(&service);

    const int exit_code = runner.Run();

    LeaderboardManager::Instance().Shutdown();
    SeasonManager::Instance().Shutdown();

    return exit_code;
}
