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
struct FGatewayFrame;

UCLASS(Config = Game)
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

    /**
     * 开发期登录（默认关闭，Config=Game）：
     * 连接网关 → 发 auth("mock:<DevMockSteamId>") → auth_ok 后拉取 GetCurrency / GetPlayerInfo → 刷新 HUD。
     * 返回 false 表示会话没能启动（开关关闭 / protobuf 未启用 / 网关建连失败），调用方应走本地兜底。
     */
    bool StartDevGatewaySession();

    /** 实际生效的 bDevMockLogin（可能被 Saved/Config 覆盖） */
    bool IsDevMockLoginEnabled() const { return bDevMockLogin; }

    /** 通关结算后重新拉金币/等级刷新 HUD（由 TowerManager 在 CompleteFloor 成功后调用） */
    void RefreshPlayerSnapshotFromGateway();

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

    // ===== 开发期登录（DefaultGame.ini：[EndlessTower.EndlessTowerGameInstance]）=====
    /** 开启后 GameMode BeginPlay 会用 mock 票据登录网关并拉一次玩家数据 */
    UPROPERTY(Config, EditAnywhere, Category = "Dev")
    bool bDevMockLogin = false;

    /** 开发期 mock SteamID，登录票据为 mock:<DevMockSteamId> */
    UPROPERTY(Config, EditAnywhere, Category = "Dev")
    FString DevMockSteamId = TEXT("76561198000000001");

private:
    void SendDevAuth();
    void RequestPlayerSnapshot(uint64 SteamId);
    void RefreshProgressHUD();
    void ReportGatewayFailure(const TCHAR* What, const FGatewayFrame& Frame);

    /** 打印 bDevMockLogin 的最终值，并检查是否被 Saved/Config 覆盖 */
    void LogDevConfigResolution();

    bool bDevSessionStarted = false;

    // 最近一次 RPC 结果，-1 表示未知（HUD 显示 --）
    int64 DevGold = -1;
    int32 DevLevel = -1;
};
