#include "Managers/SteamManager.h"

bool USteamManager::Initialize()
{
#ifdef STEAMWORKS_SDK
    bSteamInitialized = SteamAPI_Init();
    if (bSteamInitialized)
    {
        SteamUserID = SteamUser()->GetSteamID();
        UE_LOG(LogTemp, Log, TEXT("Steam initialized successfully"));
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("Failed to initialize Steam"));
    }
    return bSteamInitialized;
#else
    UE_LOG(LogTemp, Warning, TEXT("Steamworks SDK not available"));
    return false;
#endif
}

void USteamManager::Shutdown()
{
#ifdef STEAMWORKS_SDK
    if (bSteamInitialized)
    {
        SteamAPI_Shutdown();
        bSteamInitialized = false;
        UE_LOG(LogTemp, Log, TEXT("Steam shutdown"));
    }
#endif
}

bool USteamManager::IsSteamInitialized() const
{
#ifdef STEAMWORKS_SDK
    return bSteamInitialized;
#else
    return false;
#endif
}

uint64 USteamManager::GetSteamID() const
{
#ifdef STEAMWORKS_SDK
    if (bSteamInitialized)
    {
        return SteamUserID.ConvertToUint64();
    }
#endif
    return 0;
}

FString USteamManager::GetSteamUserName() const
{
#ifdef STEAMWORKS_SDK
    if (bSteamInitialized)
    {
        return FString(SteamFriends()->GetPersonaName());
    }
#endif
    return FString("Player");
}

bool USteamManager::UnlockAchievement(const FString& AchievementID)
{
#ifdef STEAMWORKS_SDK
    if (bSteamInitialized)
    {
        bool bUnlocked = SteamUserStats()->SetAchievement(TCHAR_TO_UTF8(*AchievementID));
        if (bUnlocked)
        {
            SteamUserStats()->StoreStats();
            UE_LOG(LogTemp, Log, TEXT("Achievement unlocked: %s"), *AchievementID);
        }
        return bUnlocked;
    }
#endif
    return false;
}

void USteamManager::UpdateLeaderboard(const FString& LeaderboardName, int32 Score)
{
#ifdef STEAMWORKS_SDK
    if (bSteamInitialized)
    {
        SteamUserStats()->FindLeaderboard(TCHAR_TO_UTF8(*LeaderboardName), [Score](SteamLeaderboard_t leaderboard, ELeaderboardFindResult result) {
            if (result == k_ELeaderboardFindResult_Found)
            {
                SteamUserStats()->UploadLeaderboardScore(leaderboard, k_ELeaderboardUploadScoreMethod_KeepBest, Score, nullptr, 0);
            }
        });
    }
#endif
}

void USteamManager::ShowOverlay()
{
#ifdef STEAMWORKS_SDK
    if (bSteamInitialized)
    {
        SteamFriends()->ActivateGameOverlay(nullptr);
    }
#endif
}