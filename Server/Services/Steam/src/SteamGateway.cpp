#include "SteamGateway.h"

#include "../../../Common/include/Logger.h"

namespace
{
void SetUnavailable(std::string* error, const char* operation)
{
    if (error != nullptr)
    {
        *error = std::string("Steam gateway is not configured for ") + operation;
    }
}
}

SteamSessionValidation UnavailableSteamGateway::ValidateSession(uint64_t steam_id,
                                                                const std::string& session_token,
                                                                std::string* error)
{
    (void)steam_id;
    (void)session_token;
    SetUnavailable(error, "ValidateSession");
    return SteamSessionValidation::kUnavailable;
}

bool UnavailableSteamGateway::UnlockAchievement(uint64_t steam_id,
                                                const std::string& achievement_id,
                                                std::string* error)
{
    (void)steam_id;
    (void)achievement_id;
    SetUnavailable(error, "UnlockAchievement");
    return false;
}

bool UnavailableSteamGateway::UpdateLeaderboard(uint64_t steam_id,
                                                const std::string& leaderboard_name, int32_t score,
                                                std::string* error)
{
    (void)steam_id;
    (void)leaderboard_name;
    (void)score;
    SetUnavailable(error, "UpdateLeaderboard");
    return false;
}

bool UnavailableSteamGateway::SyncCloudSave(uint64_t steam_id, const std::string& save_data,
                                            std::string* error)
{
    (void)steam_id;
    (void)save_data;
    SetUnavailable(error, "SyncCloudSave");
    return false;
}

std::shared_ptr<ISteamGateway> CreateSteamGateway()
{
    LOG_WARN("Steamworks SDK is not present; Steam gateway is unavailable "
             "(platform-dependent RPCs return SERVICE_UNAVAILABLE)");
    return std::make_shared<UnavailableSteamGateway>();
}
