#include "Managers/NetworkManager.h"

#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Network/ClientErrorCodes.h"
#include "Network/ServiceClients.h"

namespace
{
    const TCHAR* const NetworkSection = TEXT("Network");
    const TCHAR* const GatewayUrlKey = TEXT("GatewayUrl");
    const TCHAR* const ReconnectAttemptsKey = TEXT("ReconnectAttempts");
    const TCHAR* const ReconnectDelayKey = TEXT("ReconnectDelaySeconds");

    // 网关端口固定 8000（Doc/概要设计/…（可落地版）4.2）；路径与正式环境 WSS 域名待确认
    const TCHAR* const DefaultGatewayUrl = TEXT("ws://127.0.0.1:8000");
}

bool UNetworkManager::Initialize()
{
    const FString ConfigPath = FPaths::ProjectConfigDir() / TEXT("DefaultGame.ini");

    GConfig->GetString(NetworkSection, GatewayUrlKey, ConfiguredGatewayUrl, ConfigPath);
    if (ConfiguredGatewayUrl.IsEmpty())
    {
        ConfiguredGatewayUrl = DefaultGatewayUrl;
        UE_LOG(LogTemp, Warning, TEXT("NetworkManager: [Network] GatewayUrl 未配置，回退到 %s"), DefaultGatewayUrl);
    }

    GConfig->GetInt(NetworkSection, ReconnectAttemptsKey, MaxReconnectAttempts, ConfigPath);
    GConfig->GetFloat(NetworkSection, ReconnectDelayKey, ReconnectDelaySeconds, ConfigPath);

    Transport = FGatewayTransport::Create(ConfiguredGatewayUrl, MaxReconnectAttempts, ReconnectDelaySeconds);

    AuthClient = MakeShared<FAuthServiceClient>(Transport);
    CharacterClient = MakeShared<FCharacterServiceClient>(Transport);
    SkillClient = MakeShared<FSkillServiceClient>(Transport);
    TowerClient = MakeShared<FTowerServiceClient>(Transport);
    CombatClient = MakeShared<FCombatServiceClient>(Transport);
    SeasonClient = MakeShared<FSeasonServiceClient>(Transport);
    TradeClient = MakeShared<FTradeServiceClient>(Transport);
    ItemClient = MakeShared<FItemServiceClient>(Transport);
    SteamClient = MakeShared<FSteamServiceClient>(Transport);
    AntiCheatClient = MakeShared<FAntiCheatServiceClient>(Transport);

    UE_LOG(LogTemp, Log, TEXT("NetworkManager initialized, gateway=%s"), *ConfiguredGatewayUrl);
    return true;
}

void UNetworkManager::Shutdown()
{
    if (Transport.IsValid())
    {
        Transport->Disconnect();
    }

    AuthClient.Reset();
    CharacterClient.Reset();
    SkillClient.Reset();
    TowerClient.Reset();
    CombatClient.Reset();
    SeasonClient.Reset();
    TradeClient.Reset();
    ItemClient.Reset();
    SteamClient.Reset();
    AntiCheatClient.Reset();
    Transport.Reset();

    UE_LOG(LogTemp, Log, TEXT("NetworkManager shutdown"));
}

bool UNetworkManager::ConnectToGateway()
{
    if (!Transport.IsValid())
    {
        UE_LOG(LogTemp, Error, TEXT("NetworkManager: 未初始化，无法连接网关"));
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("NetworkManager: 连接网关 %s"), *Transport->GetUrl());
    Transport->Connect();
    return true;
}

void UNetworkManager::Disconnect()
{
    if (Transport.IsValid())
    {
        Transport->Disconnect();
    }
}

bool UNetworkManager::IsConnected() const
{
    return Transport.IsValid() && Transport->IsConnected();
}

FString UNetworkManager::GetGatewayUrl() const
{
    return Transport.IsValid() ? Transport->GetUrl() : ConfiguredGatewayUrl;
}

FString UNetworkManager::GetSessionToken() const
{
    return Transport.IsValid() ? Transport->GetSessionToken() : FString();
}

void UNetworkManager::SetOnPush(FOnGatewayPush Handler)
{
    if (Transport.IsValid())
    {
        Transport->OnPush = MoveTemp(Handler);
    }
}

void UNetworkManager::SetOnStateChanged(FOnGatewayStateChanged Handler)
{
    if (Transport.IsValid())
    {
        Transport->OnStateChanged = MoveTemp(Handler);
    }
}

int32 UNetworkManager::SendRaw(const FString& MessageId, const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    if (!Transport.IsValid())
    {
        FGatewayEnvelope Failure;
        Failure.bIsResponse = true;
        Failure.MessageId = MessageId;
        Failure.Code = ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.ErrorMessage = TEXT("传输层未初始化");
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return 0;
    }

    return Transport->SendRequest(MessageId, Payload, MoveTemp(OnResponse));
}

FAuthServiceClient* UNetworkManager::GetAuthClient() const { return AuthClient.Get(); }
FCharacterServiceClient* UNetworkManager::GetCharacterClient() const { return CharacterClient.Get(); }
FSkillServiceClient* UNetworkManager::GetSkillClient() const { return SkillClient.Get(); }
FTowerServiceClient* UNetworkManager::GetTowerClient() const { return TowerClient.Get(); }
FCombatServiceClient* UNetworkManager::GetCombatClient() const { return CombatClient.Get(); }
FSeasonServiceClient* UNetworkManager::GetSeasonClient() const { return SeasonClient.Get(); }
FTradeServiceClient* UNetworkManager::GetTradeClient() const { return TradeClient.Get(); }
FItemServiceClient* UNetworkManager::GetItemClient() const { return ItemClient.Get(); }
FSteamServiceClient* UNetworkManager::GetSteamClient() const { return SteamClient.Get(); }
FAntiCheatServiceClient* UNetworkManager::GetAntiCheatClient() const { return AntiCheatClient.Get(); }
