#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "UObject/ObjectPtr.h"
#include "EndlessTowerGameMode.generated.h"

class ATowerFloorActor;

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

    /** 生成指定层：房间+走廊布局、3–5 个假人，并把玩家放到本层起点 */
    void BuildFloor(int32 FloorNumber);

public:
    /** 传送门调用：结算占位奖励并进入下一层 */
    void AdvanceFloor();

    int32 GetGold() const { return Gold; }
    int32 GetExperience() const { return Experience; }
    int32 GetTowerSeed() const { return TowerSeed; }

protected:
    void UpdateFloorHUD();

    /** 下一帧真正销毁旧层并铺新层，避免在传送门自身的 Overlap 回调里销毁它 */
    void AdvanceFloorInternal();

    UPROPERTY()
    TObjectPtr<ATowerFloorActor> CurrentFloorActor;

    /** 塔的全局种子：同一 seed 每层布局可复现 */
    UPROPERTY(EditDefaultsOnly, Category = "Tower")
    int32 TowerSeed = 20261219;

    UPROPERTY(VisibleAnywhere, Category = "Tower")
    int32 Gold = 0;

    UPROPERTY(VisibleAnywhere, Category = "Tower")
    int32 Experience = 0;

    /** 塔层原点（PlayerStart 位置），每层都从这里铺开 */
    FVector FloorOrigin = FVector::ZeroVector;

    bool bAdvancingFloor = false;

    /** 本层是否已把 Pawn 放到起点（Pawn 可能晚于 GameMode::BeginPlay 生成） */
    bool bPlayerPlacedForFloor = false;
};
