#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "EndlessTowerGameInstance.generated.h"

class USteamManager;
class UNetworkManager;
class UCharacterManager;
class USkillManager;
class UTowerManager;
class UUIManager;
class UAudioManager;

UCLASS()
class ENDLESSTOWER_API UEndlessTowerGameInstance : public UGameInstance
{
    GENERATED_BODY()

public:
    virtual void Init() override;
    virtual void Shutdown() override;

    // Getters for managers
    USteamManager* GetSteamManager() const { return SteamManager; }
    UNetworkManager* GetNetworkManager() const { return NetworkManager; }
    UCharacterManager* GetCharacterManager() const { return CharacterManager; }
    USkillManager* GetSkillManager() const { return SkillManager; }
    UTowerManager* GetTowerManager() const { return TowerManager; }
    UUIManager* GetUIManager() const { return UIManager; }
    UAudioManager* GetAudioManager() const { return AudioManager; }

    // Game state management
    void SetPlayerSteamID(uint64 InSteamID);
    uint64 GetPlayerSteamID() const { return PlayerSteamID; }

    void SetIsLoggedIn(bool bInLoggedIn);
    bool IsLoggedIn() const { return bIsLoggedIn; }

protected:
    // Managers
    UPROPERTY()
    USteamManager* SteamManager;

    UPROPERTY()
    UNetworkManager* NetworkManager;

    UPROPERTY()
    UCharacterManager* CharacterManager;

    UPROPERTY()
    USkillManager* SkillManager;

    UPROPERTY()
    UTowerManager* TowerManager;

    UPROPERTY()
    UUIManager* UIManager;

    UPROPERTY()
    UAudioManager* AudioManager;

    // Game state
    uint64 PlayerSteamID;
    bool bIsLoggedIn;
};
