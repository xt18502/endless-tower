#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Network/GatewayTransport.h"
#include "UObject/NoExportTypes.h"
#include "NetworkManager.generated.h"

class FAuthServiceClient;
class FCharacterServiceClient;
class FSkillServiceClient;
class FTowerServiceClient;
class FCombatServiceClient;
class FSeasonServiceClient;
class FTradeServiceClient;
class FItemServiceClient;
class FSteamServiceClient;
class FAntiCheatServiceClient;

/**
 * 网络门面。
 *
 * 客户端只与网关（8000）建立一条 WebSocket，业务服务（8001–8009）一律不直连：
 *  - 传输、消息号路由、请求/响应关联、重连、GameThread 回调都在 FGatewayTransport；
 *  - 各业务接口按服务拆到 ServiceClients.h 的客户端封装里；
 *  - 网关地址、重连参数从 Config/DefaultGame.ini 的 [Network] 段读取。
 *
 * 本类不解析业务载荷：网关 JSON 字段名尚待契约确认（见 Client/Docs/接入层契约待确认项.md）。
 */
UCLASS()
class ENDLESSTOWER_API UNetworkManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // 连接管理
    bool ConnectToGateway();
    void Disconnect();
    bool IsConnected() const;
    FString GetGatewayUrl() const;
    FString GetSessionToken() const;

    // 服务器推送与连接状态
    void SetOnPush(FOnGatewayPush Handler);
    void SetOnStateChanged(FOnGatewayStateChanged Handler);

    // 通用发送（文档未登记消息号的接口使用）
    int32 SendRaw(const FString& MessageId, const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);

    // 各 service 客户端封装
    FAuthServiceClient* GetAuthClient() const;
    FCharacterServiceClient* GetCharacterClient() const;
    FSkillServiceClient* GetSkillClient() const;
    FTowerServiceClient* GetTowerClient() const;
    FCombatServiceClient* GetCombatClient() const;
    FSeasonServiceClient* GetSeasonClient() const;
    FTradeServiceClient* GetTradeClient() const;
    FItemServiceClient* GetItemClient() const;
    FSteamServiceClient* GetSteamClient() const;
    FAntiCheatServiceClient* GetAntiCheatClient() const;

private:
    TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Transport;

    TSharedPtr<FAuthServiceClient> AuthClient;
    TSharedPtr<FCharacterServiceClient> CharacterClient;
    TSharedPtr<FSkillServiceClient> SkillClient;
    TSharedPtr<FTowerServiceClient> TowerClient;
    TSharedPtr<FCombatServiceClient> CombatClient;
    TSharedPtr<FSeasonServiceClient> SeasonClient;
    TSharedPtr<FTradeServiceClient> TradeClient;
    TSharedPtr<FItemServiceClient> ItemClient;
    TSharedPtr<FSteamServiceClient> SteamClient;
    TSharedPtr<FAntiCheatServiceClient> AntiCheatClient;

    FString ConfiguredGatewayUrl;
    int32 MaxReconnectAttempts = 3;
    float ReconnectDelaySeconds = 2.0f;
};
