#include "SteamGateway.h"
#include "SteamRepositoryFactory.h"
#include "SteamServiceImpl.h"

#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ServiceRunner.h"

int main(int argc, char** argv)
{
    ServiceRunner runner("SteamService");

    if (!runner.Initialize())
    {
        return 1;
    }

    auto repository = CreateSteamRepository();
    auto gateway = CreateSteamGateway();

    if (!gateway->Available())
    {
        LOG_WARN("Steam gateway is unavailable: UnlockAchievement/UpdateLeaderboard/SyncCloudSave "
                 "return SERVICE_UNAVAILABLE; ValidateSession only succeeds for sessions already "
                 "persisted in steam_session");
    }

    if (runner.InternalToken().empty())
    {
        LOG_ERROR("security.internal_token is empty: UnlockAchievement/UpdateLeaderboard are "
                  "rejected with CALLER_NOT_ALLOWED (fail closed)");
    }

    SteamServiceImpl service(repository, gateway, runner.InternalToken());
    runner.RegisterService(&service);

    return runner.Run();
}
