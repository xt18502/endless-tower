#pragma once

#include "CoreMinimal.h"
#include "Network/GatewayTransport.h"
#include "UObject/NoExportTypes.h"
#include "NetworkManager.generated.h"

class FCharacterGrowthClient;
class FSkillSystemClient;
class FTowerClimbClient;
class FCombatClient;
class FSkillResonanceClient;
class FSeasonClient;
class FTradingClient;
class FItemClient;
class FSteamClient;
class FAntiCheatClient;

/**
 * 网络门面（网关协议 v1）。
 *
 * 客户端只与网关（8000）保持一条 WebSocket，业务服务 8001–8009 一律不直连：
 *  - 传输、帧编解码、心跳、发送节流、重连都在 FGatewayTransport；
 *  - 业务调用按 proto 服务拆到 ServiceClients.h 的客户端封装里；
 *  - 网关地址、心跳与限流参数从 Config/DefaultGame.ini 的 [Network] 段读取。
 *
 * 载荷是 protobuf 字节（base64 由传输层负责），本类不做业务解析。
 */
UCLASS()
class ENDLESSTOWER_API UNetworkManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // 连接：默认连接后用 auth 帧登录
    bool ConnectToGateway();
    /** 用已有 JWT 握手（两种方式：query 或 Authorization 头），成功后无需再发 auth */
    bool ConnectToGatewayWithToken(const FString& JwtToken, bool bUseHeader);
    void Disconnect();
    bool IsConnected() const;
    bool IsAuthenticated() const;

    /** protobuf 编译开关是否打开；关闭时网关不可用，ConnectToGateway 直接返回 false */
    bool IsGatewayEnabled() const;

    // 帧发送
    /** Steam 票据登录；开发期 ticket 可用 mock:<steam_id> */
    FString SendAuth(const FString& Ticket, FOnGatewayFrame OnResponse);
    FString SendCall(
        const FString& Service,
        const FString& Method,
        const TArray<uint8>& Payload,
        FOnGatewayFrame OnResponse,
        const FString& PathOverride = FString());

    FString GetGatewayUrl() const;
    /** 网关地址来源：项目 ini / Saved/Config 覆盖 / 默认值 */
    FString GetGatewayUrlSource() const { return ConfiguredGatewaySource; }
    FString GetSessionToken() const;
    uint64 GetGatewaySteamId() const;

    void SetOnHello(FOnGatewayHello Handler);
    void SetOnStateChanged(FOnGatewayStateChanged Handler);

    // 各 service 客户端封装
    FCharacterGrowthClient* GetCharacterGrowthClient() const;
    FSkillSystemClient* GetSkillSystemClient() const;
    FTowerClimbClient* GetTowerClimbClient() const;
    FCombatClient* GetCombatClient() const;
    FSkillResonanceClient* GetSkillResonanceClient() const;
    FSeasonClient* GetSeasonClient() const;
    FTradingClient* GetTradingClient() const;
    FItemClient* GetItemClient() const;
    FSteamClient* GetSteamClient() const;
    FAntiCheatClient* GetAntiCheatClient() const;

private:
    TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Transport;

    TSharedPtr<FCharacterGrowthClient> CharacterGrowthClient;
    TSharedPtr<FSkillSystemClient> SkillSystemClient;
    TSharedPtr<FTowerClimbClient> TowerClimbClient;
    TSharedPtr<FCombatClient> CombatClient;
    TSharedPtr<FSkillResonanceClient> SkillResonanceClient;
    TSharedPtr<FSeasonClient> SeasonClient;
    TSharedPtr<FTradingClient> TradingClient;
    TSharedPtr<FItemClient> ItemClient;
    TSharedPtr<FSteamClient> SteamClient;
    TSharedPtr<FAntiCheatClient> AntiCheatClient;

    FString ConfiguredGatewayUrl;
    /** 上面地址的来源（项目 ini / Saved 覆盖 / 默认值），排障时随日志输出 */
    FString ConfiguredGatewaySource;
    int32 MaxReconnectAttempts = 3;
    float ReconnectDelaySeconds = 2.0f;
    float HeartbeatIntervalSeconds = 25.0f;
    int32 RateLimitPerSecond = 30;
    int32 RateLimitBurst = 60;
};
