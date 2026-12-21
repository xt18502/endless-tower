#include "CharacterGrowthServiceImpl.h"
#include "CharacterGrowthHandler.h"
#include "LevelManager.h"
#include "AttributeManager.h"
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

    CharacterGrowthServiceImpl service;
    runner.RegisterService(&service);

    const int exit_code = runner.Run();

    CharacterGrowthHandler::Instance().Shutdown();
    AttributeManager::Instance().Shutdown();
    LevelManager::Instance().Shutdown();

    return exit_code;
}
