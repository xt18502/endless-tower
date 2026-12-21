#include "SteamServiceImpl.h"
#include "SteamManager.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("SteamService");

    if (!runner.Initialize())
    {
        return 1;
    }

    SteamManager::Instance().Initialize();

    SteamServiceImpl service;
    runner.RegisterService(&service);

    const int exit_code = runner.Run();

    SteamManager::Instance().Shutdown();

    return exit_code;
}
