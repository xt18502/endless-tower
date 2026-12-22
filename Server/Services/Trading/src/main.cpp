#include "TradingServiceImpl.h"
#include "TradingManager.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("TradingService");

    if (!runner.Initialize())
    {
        return 1;
    }

    TradingManager::Instance().Initialize();

    TradingServiceImpl service;
    runner.RegisterService(&service);

    const int exit_code = runner.Run();

    TradingManager::Instance().Shutdown();

    return exit_code;
}
