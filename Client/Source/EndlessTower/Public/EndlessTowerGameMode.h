#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "UObject/ObjectPtr.h"
#include "EndlessTowerGameMode.generated.h"

class ATowerFloorActor;
class APlayerStart;
class UTowerManager;
struct FTowerFloorParams;

UCLASS(Config = Game)
class ENDLESSTOWER_API AEndlessTowerGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AEndlessTowerGameMode();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaTime) override;

    /** 默认出生点换成 BuildFloor 算出的安全点（不再依赖地图里的 PlayerStart） */
    virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;

    /** 登录后用 RestartPlayerAtTransform 把 Pawn 强制放到安全点 */
    virtual void PostLogin(APlayerController* NewPlayer) override;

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
    /** 传送门调用：服务端模式走结算链路（BeginCombat→Submit→CompleteFloor），本地模式直接下一层 */
    void AdvanceFloor();

    /** PortalActor 触发：服务端模式下按凭据链结算，本地模式等价 AdvanceFloor */
    void HandlePortalEntered();

    int32 GetGold() const { return Gold; }
    int32 GetExperience() const { return Experience; }
    int32 GetTowerSeed() const { return TowerSeed; }

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    void UpdateFloorHUD();

    /** 服务端模式下按 GenerateFloor 下发的参数铺层（含布局摘要回填） */
    void BuildFloorFromServer(const FTowerFloorParams& Params);

    UTowerManager* GetTowerManager();

    /** 下一帧真正销毁旧层并铺新层，避免在传送门自身的 Overlap 回调里销毁它 */
    void AdvanceFloorInternal();

    /** 服务端驱动爬塔（DefaultGame.ini 可关）：True 时楼层参数来自 TowerClimbService */
    UPROPERTY(Config, EditDefaultsOnly, Category = "Tower")
    bool bUseServerTower = true;

    UPROPERTY()
    TObjectPtr<ATowerFloorActor> CurrentFloorActor;

    /** 塔的全局种子：同一 seed 每层布局可复现 */
    UPROPERTY(EditDefaultsOnly, Category = "Tower")
    int32 TowerSeed = 20261219;

    UPROPERTY(VisibleAnywhere, Category = "Tower")
    int32 Gold = 0;

    UPROPERTY(VisibleAnywhere, Category = "Tower")
    int32 Experience = 0;

    /** 塔层原点（PlayerStart 或配置固定点），每层都从这里铺开 */
    FVector FloorOrigin = FVector::ZeroVector;

    /** 地图自带墙体压住出生点时，把整层固定建在 FixedFloorOrigin（DefaultGame.ini 可配） */
    UPROPERTY(Config, EditDefaultsOnly, Category = "Tower")
    bool bUseFixedFloorOrigin = false;

    UPROPERTY(Config, EditDefaultsOnly, Category = "Tower")
    FVector FixedFloorOrigin = FVector::ZeroVector;

    /** BuildFloor 生成的安全出生点，供 ChoosePlayerStart 使用 */
    UPROPERTY()
    TObjectPtr<APlayerStart> SafePlayerStart;

    bool bAdvancingFloor = false;

    void ResolveFloorOrigin();
    void SpawnSafePlayerStart(const FVector& Location, const FRotator& Rotation);
    void PlaceLocalPlayerAtStart();
    void LogSpawnDiagnostics(APawn* Pawn) const;
};
