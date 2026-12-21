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

    TowerClimbServiceImpl service;
    runner.RegisterService(&service);

    const int exit_code = runner.Run();

    TowerProgressManager::Instance().Shutdown();
    TowerGenerator::Instance().Shutdown();

    return exit_code;
}
