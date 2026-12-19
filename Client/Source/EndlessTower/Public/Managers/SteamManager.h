#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"

#ifdef STEAMWORKS_SDK
#include "steam/steam_api.h"
#endif

#include "SteamManager.generated.h"

UCLASS()
class ENDLESSTOWER_API USteamManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    bool IsSteamInitialized() const;
    uint64 GetSteamID() const;
    FString GetSteamUserName() const;

    // Steam API functions
    bool UnlockAchievement(const FString& AchievementID);
    void UpdateLeaderboard(const FString& LeaderboardName, int32 Score);
    void ShowOverlay();

protected:
#ifdef STEAMWORKS_SDK
    bool bSteamInitialized;
    CSteamID SteamUserID;
#endif
};
