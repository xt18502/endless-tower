#include "Managers/NetworkManager.h"

#include "CoreGlobals.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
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

    /**
     * 规整网关地址：
     *  - 去掉首尾空白（ini 里 `GatewayUrl=` 后面跟空格会得到 " "）；
     *  - 允许只写 `127.0.0.1:8000`，自动补 `ws://`；
     *  - 只接受 ws/wss，其它协议一律视为无效（返回空串）。
     */
    FString NormalizeGatewayUrl(const FString& InUrl)
    {
        FString Url = InUrl.TrimStartAndEnd();
        if (Url.IsEmpty())
        {
            return FString();
        }

        if (!Url.Contains(TEXT("://")))
        {
            Url = FString::Printf(TEXT("ws://%s"), *Url);
        }

        if (!Url.StartsWith(TEXT("ws://")) && !Url.StartsWith(TEXT("wss://")))
        {
            return FString();
        }

        return Url;
    }

    /** 扫描 Saved/Config/<任意子目录>/Game.ini 里写过 GatewayUrl 的行（含空值），用于定位覆盖来源 */
    void CollectSavedGatewayOverrides(TArray<FString>& OutLines)
    {
        const FString SavedConfigDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Config"));

        TArray<FString> GameIniFiles;
        IFileManager::Get().FindFilesRecursive(GameIniFiles, *SavedConfigDir, TEXT("Game.ini"), true, false);

        for (const FString& File : GameIniFiles)
        {
            FString Content;
            if (!FFileHelper::LoadFileToString(Content, *File))
            {
                continue;
            }

            TArray<FString> Lines;
            Content.ParseIntoArrayLines(Lines, false);
            for (const FString& Line : Lines)
            {
                if (Line.Contains(GatewayUrlKey))
                {
                    // 原样打出 "文件 :: GatewayUrl=..."，空值一眼可见
                    OutLines.Add(FString::Printf(TEXT("%s :: %s"), *File, *Line.TrimStartAndEnd()));
                    break;
                }
            }
        }
    }
}

bool UNetworkManager::Initialize()
{
    const FString ProjectIni = FPaths::ProjectConfigDir() / TEXT("DefaultGame.ini");

    // 1) 合并配置：DefaultGame.ini + Saved/Config/<Platform>/Game.ini（编辑器里改的设置落这里）
    FString MergedValue;
    const bool bMergedFound = GConfig->GetString(NetworkSection, GatewayUrlKey, MergedValue, GGameIni);

    // 2) 项目 ini 里的原始值（Saved 覆盖为空时用它兜底）
    FString ProjectValue;
    const bool bProjectFound = GConfig->GetString(NetworkSection, GatewayUrlKey, ProjectValue, ProjectIni);

    TArray<FString> OverrideFiles;
    CollectSavedGatewayOverrides(OverrideFiles);

    const FString MergedUrl = NormalizeGatewayUrl(MergedValue);
    const FString ProjectUrl = NormalizeGatewayUrl(ProjectValue);

    FString UrlSource;
    if (!MergedUrl.IsEmpty())
    {
        ConfiguredGatewayUrl = MergedUrl;
        UrlSource = (MergedUrl == ProjectUrl) ? TEXT("项目 ini [Network]") : TEXT("Saved/Config 覆盖");
    }
    else if (!ProjectUrl.IsEmpty())
    {
        ConfiguredGatewayUrl = ProjectUrl;
        UrlSource = TEXT("项目 ini [Network]（合并值为空或非法，已忽略覆盖）");
    }
    else
    {
        ConfiguredGatewayUrl = DefaultGatewayUrl;
        UrlSource = TEXT("默认值（配置缺失或为空）");
        UE_LOG(LogTemp, Warning, TEXT("[Config] [Network] GatewayUrl 未配置或为空，回退默认 %s"), DefaultGatewayUrl);
    }

    UE_LOG(LogTemp, Log, TEXT("[Config] GatewayUrl section=%s key=%s project='%s'(found=%d) merged='%s'(found=%d) -> value=%s source=%s"),
        NetworkSection, GatewayUrlKey, *ProjectValue, bProjectFound ? 1 : 0,
        *MergedValue, bMergedFound ? 1 : 0, *ConfiguredGatewayUrl, *UrlSource);

    ConfiguredGatewaySource = UrlSource;

    if (bMergedFound && MergedValue.TrimStartAndEnd().IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("[Config] Saved/Config 里的 GatewayUrl 是空串，已回退到 %s；"
            "建议删掉该行或填 ws://127.0.0.1:8000"), *ConfiguredGatewayUrl);
    }

    for (const FString& OverrideLine : OverrideFiles)
    {
        UE_LOG(LogTemp, Warning, TEXT("[Config] 本地配置覆盖：%s（空值请删掉该行或填 ws://127.0.0.1:8000）"), *OverrideLine);
    }

    GConfig->GetInt(NetworkSection, ReconnectAttemptsKey, MaxReconnectAttempts, ProjectIni);
    GConfig->GetFloat(NetworkSection, ReconnectDelayKey, ReconnectDelaySeconds, ProjectIni);
    GConfig->GetFloat(NetworkSection, HeartbeatIntervalKey, HeartbeatIntervalSeconds, ProjectIni);
    GConfig->GetInt(NetworkSection, RateLimitPerSecondKey, RateLimitPerSecond, ProjectIni);
    GConfig->GetInt(NetworkSection, RateLimitBurstKey, RateLimitBurst, ProjectIni);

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

    UE_LOG(LogTemp, Log, TEXT("NetworkManager initialized, gateway=%s（来源：%s）"),
        *ConfiguredGatewayUrl, *ConfiguredGatewaySource);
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
        UE_LOG(LogTemp, Warning, TEXT("NetworkManager: 网关未启用（ENDLESTOWER_WITH_PROTOBUF=0），跳过连接；地址=%s（来源：%s）"),
            *GetGatewayUrl(), *ConfiguredGatewaySource);
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("NetworkManager: 连接网关 %s（来源：%s）"), *Transport->GetUrl(), *ConfiguredGatewaySource);

    if (Transport->GetUrl().IsEmpty())
    {
        UE_LOG(LogTemp, Error, TEXT("NetworkManager: 网关地址为空，已取消连接（检查 DefaultGame.ini [Network] GatewayUrl 与 Saved/Config 覆盖）"));
        return false;
    }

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
