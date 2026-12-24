#include "MatchmakingRepositoryFactory.h"
#include "MatchmakingServiceImpl.h"
#include "TowerClimbServiceImpl.h"
#include "TowerGateCatalog.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ServiceRunner.h"

#include <memory>

int main(int argc, char** argv)
{
    ServiceRunner runner("TowerClimbService");

    if (!runner.Initialize())
    {
        return 1;
    }

    TowerGenerator::Instance().Initialize();
    TowerProgressManager::Instance().Initialize();

    // 塔门归属：配置驱动（Config/tower_gate_map.json），缺失时匹配校验一律按门未开处理
    auto gate_catalog = std::make_shared<const TowerGateCatalog>(TowerGateCatalog::LoadFromFile());
    if (gate_catalog->Empty())
    {
        LOG_ERROR("Tower gate map is missing or empty: CreateMatchTicket rejects every tower with "
                  "MATCH_GATE_NOT_OPEN until Config/tower_gate_map.json is filled");
    }

    const auto matchmaking_repository = CreateMatchmakingRepository(gate_catalog);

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
