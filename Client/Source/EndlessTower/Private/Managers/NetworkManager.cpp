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
    const TCHAR* const HeartbeatIntervalKey = TEXT("HeartbeatIntervalSeconds");
    const TCHAR* const RateLimitPerSecondKey = TEXT("RateLimitPerSecond");
    const TCHAR* const RateLimitBurstKey = TEXT("RateLimitBurst");

    // 网关端口固定 8000（网关协议 §1）；正式环境 WSS 域名由配置覆盖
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
    GConfig->GetFloat(NetworkSection, HeartbeatIntervalKey, HeartbeatIntervalSeconds, ConfigPath);
    GConfig->GetInt(NetworkSection, RateLimitPerSecondKey, RateLimitPerSecond, ConfigPath);
    GConfig->GetInt(NetworkSection, RateLimitBurstKey, RateLimitBurst, ConfigPath);

    FGatewayTransport::FOptions Options;
    Options.Url = ConfiguredGatewayUrl;
    Options.MaxReconnectAttempts = MaxReconnectAttempts;
    Options.ReconnectDelaySeconds = ReconnectDelaySeconds;
    Options.HeartbeatIntervalSeconds = HeartbeatIntervalSeconds;
    Options.RateLimitPerSecond = RateLimitPerSecond;
    Options.RateLimitBurst = RateLimitBurst;

    Transport = FGatewayTransport::Create(Options);

    CharacterGrowthClient = MakeShared<FCharacterGrowthClient>(Transport);
    SkillSystemClient = MakeShared<FSkillSystemClient>(Transport);
    TowerClimbClient = MakeShared<FTowerClimbClient>(Transport);
    CombatClient = MakeShared<FCombatClient>(Transport);
    SkillResonanceClient = MakeShared<FSkillResonanceClient>(Transport);
    SeasonClient = MakeShared<FSeasonClient>(Transport);
    TradingClient = MakeShared<FTradingClient>(Transport);
    ItemClient = MakeShared<FItemClient>(Transport);
    SteamClient = MakeShared<FSteamClient>(Transport);
    AntiCheatClient = MakeShared<FAntiCheatClient>(Transport);

    UE_LOG(LogTemp, Log, TEXT("NetworkManager initialized, gateway=%s"), *ConfiguredGatewayUrl);
    return true;
}

void UNetworkManager::Shutdown()
{
    if (Transport.IsValid())
    {
        Transport->Disconnect();
    }

    CharacterGrowthClient.Reset();
    SkillSystemClient.Reset();
    TowerClimbClient.Reset();
    CombatClient.Reset();
    SkillResonanceClient.Reset();
    SeasonClient.Reset();
    TradingClient.Reset();
    ItemClient.Reset();
    SteamClient.Reset();
    AntiCheatClient.Reset();
    Transport.Reset();

    UE_LOG(LogTemp, Log, TEXT("NetworkManager shutdown"));
}

bool UNetworkManager::ConnectToGateway()
{
    if (!Transport.IsValid() || !Transport->IsEnabled())
    {
        UE_LOG(LogTemp, Warning, TEXT("NetworkManager: 网关未启用（ENDLESTOWER_WITH_PROTOBUF=0），跳过连接"));
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("NetworkManager: 连接网关 %s"), *Transport->GetUrl());
    Transport->Connect(EGatewayTokenCarrier::AuthFrame);
    return true;
}

bool UNetworkManager::ConnectToGatewayWithToken(const FString& JwtToken, bool bUseHeader)
{
    if (!Transport.IsValid() || !Transport->IsEnabled() || JwtToken.IsEmpty())
    {
        UE_LOG(LogTemp, Error, TEXT("NetworkManager: 连接参数无效或网关未启用"));
        return false;
    }

    Transport->Connect(bUseHeader ? EGatewayTokenCarrier::Header : EGatewayTokenCarrier::Query, JwtToken);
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

bool UNetworkManager::IsAuthenticated() const
{
    return Transport.IsValid() && Transport->IsAuthenticated();
}

bool UNetworkManager::IsGatewayEnabled() const
{
    return FGatewayTransport::IsEnabled();
}

FString UNetworkManager::SendAuth(const FString& Ticket, FOnGatewayFrame OnResponse)
{
    if (!Transport.IsValid())
    {
        FGatewayFrame Failure;
        Failure.Type = EGatewayFrameType::Error;
        Failure.Code = ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.Message = TEXT("传输层未初始化");
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return FString();
    }

    return Transport->SendAuth(Ticket, MoveTemp(OnResponse));
}

FString UNetworkManager::SendCall(
    const FString& Service,
    const FString& Method,
    const TArray<uint8>& Payload,
    FOnGatewayFrame OnResponse,
    const FString& PathOverride)
{
    if (!Transport.IsValid())
    {
        FGatewayFrame Failure;
        Failure.Type = EGatewayFrameType::Error;
        Failure.Service = Service;
        Failure.Method = Method;
        Failure.Code = ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.Message = TEXT("传输层未初始化");
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return FString();
    }

    return Transport->SendCall(Service, Method, Payload, MoveTemp(OnResponse), PathOverride);
}

FString UNetworkManager::GetGatewayUrl() const
{
    return Transport.IsValid() ? Transport->GetUrl() : ConfiguredGatewayUrl;
}

FString UNetworkManager::GetSessionToken() const
{
    return Transport.IsValid() ? Transport->GetToken() : FString();
}

uint64 UNetworkManager::GetGatewaySteamId() const
{
    return Transport.IsValid() ? Transport->GetSteamId() : 0;
}

void UNetworkManager::SetOnHello(FOnGatewayHello Handler)
{
    if (Transport.IsValid())
    {
        Transport->OnHello = MoveTemp(Handler);
    }
}

void UNetworkManager::SetOnStateChanged(FOnGatewayStateChanged Handler)
{
    if (Transport.IsValid())
    {
        Transport->OnStateChanged = MoveTemp(Handler);
    }
}

FCharacterGrowthClient* UNetworkManager::GetCharacterGrowthClient() const { return CharacterGrowthClient.Get(); }
FSkillSystemClient* UNetworkManager::GetSkillSystemClient() const { return SkillSystemClient.Get(); }
FTowerClimbClient* UNetworkManager::GetTowerClimbClient() const { return TowerClimbClient.Get(); }
FCombatClient* UNetworkManager::GetCombatClient() const { return CombatClient.Get(); }
FSkillResonanceClient* UNetworkManager::GetSkillResonanceClient() const { return SkillResonanceClient.Get(); }
FSeasonClient* UNetworkManager::GetSeasonClient() const { return SeasonClient.Get(); }
FTradingClient* UNetworkManager::GetTradingClient() const { return TradingClient.Get(); }
FItemClient* UNetworkManager::GetItemClient() const { return ItemClient.Get(); }
FSteamClient* UNetworkManager::GetSteamClient() const { return SteamClient.Get(); }
FAntiCheatClient* UNetworkManager::GetAntiCheatClient() const { return AntiCheatClient.Get(); }
