#include "AntiCheatServiceImpl.h"
#include "AntiCheatManager.h"
#include "BehaviorAnalyzer.h"
#include "ReportRepositoryFactory.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("AntiCheatService");

    if (!runner.Initialize())
    {
        return 1;
    }

    AntiCheatManager::Instance().Initialize();
    BehaviorAnalyzer::Instance().Initialize();

    auto report_repository = CreateReportRepository();
    AntiCheatServiceImpl service(report_repository);
    runner.RegisterService(&service);

    const int exit_code = runner.Run();

    BehaviorAnalyzer::Instance().Shutdown();
    AntiCheatManager::Instance().Shutdown();

    return exit_code;
}
