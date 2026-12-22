#include "MatchmakingRepositoryFactory.h"
#include "MatchmakingServiceImpl.h"
#include "TowerClimbServiceImpl.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("TowerClimbService");

    if (!runner.Initialize())
    {
        return 1;
    }

    TowerGenerator::Instance().Initialize();
    TowerProgressManager::Instance().Initialize();

    const auto matchmaking_repository = CreateMatchmakingRepository();

    // 8003 同端口提供两个 service：Run（TowerClimbService）与匹配（MatchmakingService）
    TowerClimbServiceImpl service(matchmaking_repository);
    MatchmakingServiceImpl matchmaking(matchmaking_repository);
    runner.RegisterService(&service);
    runner.RegisterService(&matchmaking);

    const int exit_code = runner.Run();

    TowerProgressManager::Instance().Shutdown();
    TowerGenerator::Instance().Shutdown();

    return exit_code;
}
