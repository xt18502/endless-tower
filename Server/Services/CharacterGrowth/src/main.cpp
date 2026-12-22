#include "CharacterGrowthServiceImpl.h"
#include "CharacterGrowthHandler.h"
#include "BreakthroughRepositoryFactory.h"
#include "LevelManager.h"
#include "AttributeManager.h"
#include "../../../Common/include/GrpcItemConsumeClient.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("CharacterGrowthService");

    if (!runner.Initialize())
    {
        return 1;
    }

    LevelManager::Instance().Initialize();
    AttributeManager::Instance().Initialize();
    CharacterGrowthHandler::Instance().Initialize();

    auto breakthrough_repository = CreateBreakthroughRepository();
    auto item_consumer = std::make_shared<GrpcItemConsumeClient>(
        "127.0.0.1:8004", "CharacterGrowthService", runner.InternalToken());

    CharacterGrowthServiceImpl service(breakthrough_repository, item_consumer);
    runner.RegisterService(&service);

    const int exit_code = runner.Run();

    CharacterGrowthHandler::Instance().Shutdown();
    AttributeManager::Instance().Shutdown();
    LevelManager::Instance().Shutdown();

    return exit_code;
}
