#include "EndlessTowerGameInstance.h"
#include "Managers/SteamManager.h"
#include "Managers/NetworkManager.h"
#include "Managers/CharacterManager.h"
#include "Managers/SkillManager.h"
#include "Managers/TowerManager.h"
#include "Managers/UIManager.h"
#include "Managers/AudioManager.h"

void UEndlessTowerGameInstance::Init()
{
    Super::Init();

    // Initialize managers
    SteamManager = NewObject<USteamManager>();
    NetworkManager = NewObject<UNetworkManager>();
    CharacterManager = NewObject<UCharacterManager>();
    SkillManager = NewObject<USkillManager>();
    TowerManager = NewObject<UTowerManager>();
    // Outer 必须是 GameInstance：UIManager 通过 GetTypedOuter<UGameInstance>() 取世界与本地玩家
    UIManager = NewObject<UUIManager>(this);
    AudioManager = NewObject<UAudioManager>();

    // Initialize each manager
    if (SteamManager)
    {
        SteamManager->Initialize();
    }

    if (NetworkManager)
    {
        NetworkManager->Initialize();
    }

    if (CharacterManager)
    {
        CharacterManager->Initialize();
    }

    if (SkillManager)
    {
        SkillManager->Initialize();
    }

    if (TowerManager)
    {
        TowerManager->Initialize();
    }

    if (UIManager)
    {
        UIManager->Initialize();
    }

    if (AudioManager)
    {
        AudioManager->Initialize();
    }

    // Set default values
    PlayerSteamID = 0;
    bIsLoggedIn = false;

    UE_LOG(LogTemp, Log, TEXT("EndlessTowerGameInstance initialized"));
}

void UEndlessTowerGameInstance::Shutdown()
{
    // Shutdown managers in reverse order
    if (AudioManager)
    {
        AudioManager->Shutdown();
    }

    if (UIManager)
    {
        UIManager->Shutdown();
    }

    if (TowerManager)
    {
        TowerManager->Shutdown();
    }

    if (SkillManager)
    {
        SkillManager->Shutdown();
    }

    if (CharacterManager)
    {
        CharacterManager->Shutdown();
    }

    if (NetworkManager)
    {
        NetworkManager->Shutdown();
    }

    if (SteamManager)
    {
        SteamManager->Shutdown();
    }

    Super::Shutdown();

    UE_LOG(LogTemp, Log, TEXT("EndlessTowerGameInstance shutdown"));
}

void UEndlessTowerGameInstance::SetPlayerSteamID(uint64 InSteamID)
{
    PlayerSteamID = InSteamID;
    UE_LOG(LogTemp, Log, TEXT("Player Steam ID set: %llu"), PlayerSteamID);
}

void UEndlessTowerGameInstance::SetIsLoggedIn(bool bInLoggedIn)
{
    bIsLoggedIn = bInLoggedIn;
    UE_LOG(LogTemp, Log, TEXT("Login status changed: %s"), bInLoggedIn ? TEXT("true") : TEXT("false"));
}