#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "UObject/ObjectPtr.h"
#include "EndlessTowerGameMode.generated.h"

class ADummyTarget;

UCLASS()
class ENDLESSTOWER_API AEndlessTowerGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AEndlessTowerGameMode();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaTime) override;

    // Game state management
    void StartGame();
    void PauseGame();
    void ResumeGame();
    void EndGame();

    // Player management
    void OnPlayerJoined(APlayerController* NewPlayer);
    void OnPlayerLeft(APlayerController* ExitingPlayer);

    // Tower management
    void StartTowerClimb();
    void CompleteTowerFloor(int32 FloorNumber, bool Victory);

protected:
    // Game state
    bool bGameStarted;
    bool bGamePaused;
    int32 CurrentFloor;

    // Helper functions
    void InitializeGameSystems();
    void SetupPlayerController(APlayerController* PlayerController);

    /** 在玩家前方生成训练假人（玩家尚未生成时下一帧重试） */
    void SpawnTrainingDummy();

    UPROPERTY()
    TObjectPtr<ADummyTarget> TrainingDummy;

    int32 DummySpawnRetries = 0;
};
