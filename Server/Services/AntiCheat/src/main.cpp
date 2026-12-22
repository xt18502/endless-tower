#include "AntiCheatServiceImpl.h"
#include "AntiCheatAdminServiceImpl.h"
#include "AdminAuthGuard.h"
#include "AdminRepositoryFactory.h"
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

    // 管理面与对外 service 同进程同端口，鉴权独立（x-admin-token + IP 白名单）
    auto admin_repository = CreateAdminRepository();
    const AdminAuthConfig admin_config = AdminAuthGuard::LoadConfig();
    AdminLimits admin_limits;
    admin_limits.cooldown_max_seconds = admin_config.cooldown_max_seconds;
    admin_limits.idempotency_ttl_days = admin_config.idempotency_ttl_days;
    AntiCheatAdminServiceImpl admin_service(report_repository, admin_repository,
                                            AdminAuthGuard(admin_config), admin_limits);
    runner.RegisterService(&admin_service);

    const int exit_code = runner.Run();

    BehaviorAnalyzer::Instance().Shutdown();
    AntiCheatManager::Instance().Shutdown();

    return exit_code;
}
