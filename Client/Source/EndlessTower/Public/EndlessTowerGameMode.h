#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "EndlessTowerGameMode.generated.h"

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

    // 塔入口：设置当前塔 id 后查询/解锁塔门（8004 ItemService）
    void SetCurrentTowerId(const FString& TowerId);
    void UnlockCurrentTowerGate(uint32 GateId, uint32 CollectedFragments);

protected:
    // Game state
    bool bGameStarted;
    bool bGamePaused;
    int32 CurrentFloor;
    // 当前塔 id：由塔选择流程调用 SetCurrentTowerId 写入，为空表示尚未进入具体塔
    FString CurrentTowerId;

    // Helper functions
    void InitializeGameSystems();
    // 登录后拉取 8004 数据（背包三页 + 邮件），结果只落日志，界面暂未铺
    void RequestItemSnapshot(uint64 SteamID);
    void SetupPlayerController(APlayerController* PlayerController);
};
