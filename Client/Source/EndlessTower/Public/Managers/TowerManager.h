#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Tower/TowerFloorParams.h"
#include "UObject/NoExportTypes.h"
#include "TowerManager.generated.h"

class UNetworkManager;
class UUIManager;
class UEndlessTowerGameInstance;
struct FGatewayFrame;

UENUM(BlueprintType)
enum class EFloorType : uint8
{
    Normal,
    Elite,
    Boss
};

USTRUCT(BlueprintType)
struct FFloorLayout
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 FloorNumber;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    EFloorType Type;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 RoomCount;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    TArray<int32> MonsterIDs;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    TArray<int32> ItemIDs;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 Difficulty;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 RecommendedPower;
};

USTRUCT(BlueprintType)
struct FPlayerTowerProgress
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int32 CurrentFloor;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int32 HighestFloor;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int64 TotalPlayTime;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int32 TotalDefeats;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int64 LastSaveTime;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    bool bInProgress;
};

/**
 * 爬塔管理。
 *
 * 两种模式：
 *  - 本地模式（bUseServerTower=False）：GenerateFloor 本地摇参数，奖励占位，不连服务端；
 *  - 服务端模式（bUseServerTower=True）：严格按 tower_climb.proto / combat.proto 的凭据链走
 *      GetTowerProgress → GenerateFloor（下发种子/房间数/怪物池）
 *      → ReportFloorLayout（登记布局摘要）
 *      → BeginCombat（回传 params_digest）→ SubmitCombatResult（回传 layout_digest，拿 settlement_id）
 *      → CompleteFloor（携带 settlement_id）→ 刷新快照 → GenerateFloor(下一层)
 *    服务端拒绝时按业务码分流：4001 重新生成、4008 重新生成、4010 重新战斗、-5 同 settlement 重试一次。
 */
UCLASS()
class ENDLESSTOWER_API UTowerManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // Tower progress
    void SetTowerProgress(const FPlayerTowerProgress& Progress);
    FPlayerTowerProgress GetTowerProgress() const;
    void UpdateCurrentFloor(int32 NewFloor);
    void UpdateHighestFloor(int32 NewFloor);

    // Floor generation
    FFloorLayout GenerateFloor(int32 FloorNumber, const TArray<FString>& PlayerTags);
    EFloorType GetFloorType(int32 FloorNumber) const;

    // Floor completion
    void CompleteFloor(int32 FloorNumber, bool Victory);
    int32 CalculateExpReward(int32 FloorNumber, EFloorType Type) const;
    int32 CalculateGoldReward(int32 FloorNumber, EFloorType Type) const;

    // Save/load
    void SaveProgress();
    void LoadProgress();

    // ===== 服务端驱动爬塔（GameMode 在 BeginPlay 接线）=====
    void SetNetworkManager(UNetworkManager* InNetworkManager);
    void SetUIManager(UUIManager* InUIManager);
    void SetGameInstance(UEndlessTowerGameInstance* InGameInstance);

    /** 切换本地/服务端模式；服务端模式下 GenerateFloor 等本地参数不再使用 */
    void SetServerDriven(bool bEnabled);
    bool IsServerDriven() const { return bServerDriven; }

    /** 登录成功后调用（auth_ok 拿到 steam_id）：拉进度并请求第一层参数 */
    void StartServerTower(uint64 InSteamId);

    /** 传送门触发：服务端模式走 BeginCombat→SubmitCombatResult→CompleteFloor→下一层 */
    void EnterPortalServer();

    /** 楼层建好后由 GameMode 回填布局摘要与怪物 id，供登记与结算回传 */
    void SetLayoutDigest(const FString& InDigest, const TArray<int32>& InMonsterIds);

    /** 退出/切层前把当前层进度写回服务端（SaveProgress） */
    void SaveServerProgress(int32 FloorNumber);

    /** GameMode 注册回调：收到 GenerateFloor 参数后铺层 */
    void OnFloorReady(TFunction<void(const FTowerFloorParams&)> InHandler);

    /** 本层种子/参数是否已被服务端判失效（4008），需要重新 GenerateFloor */
    bool IsFloorBlocked() const { return bFloorBlocked; }

    const FTowerFloorParams& GetServerFloorParams() const { return ServerFloorParams; }

    /** 服务端链路不可用（auth / GenerateFloor / RPC 失败）时回调，GameMode 用它铺本地占位层 */
    void SetServerFailureHandler(TFunction<void(const FString&)> InHandler);

    /** 上报服务端链路不可用：只记录并回调，不自动重试（重试由玩家再次进传送门触发） */
    void ReportServerUnavailable(const FString& Reason);

protected:
    FPlayerTowerProgress TowerProgress;
    const int32 EliteInterval = 10;
    const int32 BossInterval = 20;
    const int32 BaseExpReward = 100;
    const int32 BaseGoldReward = 50;

    // Helper functions
    int32 CalculateDifficulty(int32 FloorNumber) const;
    TArray<int32> GenerateMonsterList(int32 FloorNumber, int32 Count) const;
    TArray<int32> GenerateItemList(int32 FloorNumber, int32 Count) const;

private:
    // ---- 服务端链路 ----
    void RequestProgress();
    void RequestGenerateFloor(int32 FloorNumber);
    void ReportLayout();
    void BeginCombat();
    void SubmitCombatResult();
    void CompleteFloorOnServer(const FString& SettlementId, int32 Attempt);
    void RefreshPlayerSnapshot();

    void HandleGatewayError(const TCHAR* What, const FGatewayFrame& Frame);
    void HandleBusinessError(const TCHAR* What, int32 Code);
    void Notify(const FString& Message, bool bError);

    UPROPERTY()
    UNetworkManager* NetworkManager = nullptr;

    UPROPERTY()
    UUIManager* UIManager = nullptr;

    UPROPERTY()
    UEndlessTowerGameInstance* GameInstance = nullptr;

    bool bServerDriven = false;

    /** 服务端判 4008（种子过期/布局未登记）：下一条链路必须重新 GenerateFloor */
    bool bFloorBlocked = false;

    /** 已发出 ReportFloorLayout，等回包期间禁止重复提交 */
    bool bAwaitingLayoutReport = false;

    /** BeginCombat→SubmitCombatResult 之间：避免传送门重复触发 */
    bool bCombatInFlight = false;

    bool bLoggedServerDisabled = false;

    uint64 ServerSteamId = 0;
    int32 ServerFloor = 1;

    double CombatStartSeconds = 0.0;

    FTowerFloorParams ServerFloorParams;
    TArray<int32> ServerMonsterIds;
    FString LayoutDigest;
    FString CombatId;

    TFunction<void(const FTowerFloorParams&)> FloorReadyHandler;

    /** 服务端链路失败回调：GameMode 收到后铺本地占位层，避免空场 */
    TFunction<void(const FString&)> ServerFailureHandler;
};
