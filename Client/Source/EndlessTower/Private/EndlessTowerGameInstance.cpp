#include "EndlessTowerGameInstance.h"
#include "Managers/SteamManager.h"
#include "Managers/NetworkManager.h"
#include "Managers/CharacterManager.h"
#include "Managers/SkillManager.h"
#include "Managers/TowerManager.h"
#include "Managers/UIManager.h"
#include "Managers/AudioManager.h"
#include "Network/ClientErrorCodes.h"
#include "Network/GatewayEnvelope.h"
#include "Network/ServiceClients.h"

#include "ProtoGenSupport/EndlessTowerProto.h"

void UEndlessTowerGameInstance::Init()
{
    Super::Init();

    // Initialize managers
    SteamManager = NewObject<USteamManager>();
    NetworkManager = NewObject<UNetworkManager>();
    CharacterManager = NewObject<UCharacterManager>();
    SkillManager = NewObject<USkillManager>();
    TowerManager = NewObject<UTowerManager>();
    // Outer 必须是 GameInstance：UIManager 通过 GetTypedOuter<UGameInstance>() 取世界与本地玩家
    UIManager = NewObject<UUIManager>(this);
    AudioManager = NewObject<UAudioManager>();

    // Initialize each manager
    if (SteamManager)
    {
        SteamManager->Initialize();
    }

    if (NetworkManager)
    {
        NetworkManager->Initialize();
    }

    if (CharacterManager)
    {
        CharacterManager->Initialize();
    }

    if (SkillManager)
    {
        SkillManager->Initialize();
    }

    if (TowerManager)
    {
        TowerManager->Initialize();
    }

    if (UIManager)
    {
        UIManager->Initialize();
    }

    if (AudioManager)
    {
        AudioManager->Initialize();
    }

    // 塔管理器需要网关客户端、UI 与 GameInstance 才能走服务端爬塔闭环
    if (TowerManager)
    {
        TowerManager->SetNetworkManager(NetworkManager);
        TowerManager->SetUIManager(UIManager);
        TowerManager->SetGameInstance(this);
    }

    // Set default values
    PlayerSteamID = 0;
    bIsLoggedIn = false;

    UE_LOG(LogTemp, Log, TEXT("EndlessTowerGameInstance initialized"));
}

void UEndlessTowerGameInstance::Shutdown()
{
    // Shutdown managers in reverse order
    if (AudioManager)
    {
        AudioManager->Shutdown();
    }

    if (UIManager)
    {
        UIManager->Shutdown();
    }

    if (TowerManager)
    {
        TowerManager->Shutdown();
    }

    if (SkillManager)
    {
        SkillManager->Shutdown();
    }

    if (CharacterManager)
    {
        CharacterManager->Shutdown();
    }

    if (NetworkManager)
    {
        NetworkManager->Shutdown();
    }

    if (SteamManager)
    {
        SteamManager->Shutdown();
    }

    Super::Shutdown();

    UE_LOG(LogTemp, Log, TEXT("EndlessTowerGameInstance shutdown"));
}

void UEndlessTowerGameInstance::SetPlayerSteamID(uint64 InSteamID)
{
    PlayerSteamID = InSteamID;
    UE_LOG(LogTemp, Log, TEXT("Player Steam ID set: %llu"), PlayerSteamID);
}

void UEndlessTowerGameInstance::SetIsLoggedIn(bool bInLoggedIn)
{
    bIsLoggedIn = bInLoggedIn;
    UE_LOG(LogTemp, Log, TEXT("Login status changed: %s"), bInLoggedIn ? TEXT("true") : TEXT("false"));
}

void UEndlessTowerGameInstance::StartDevGatewaySession()
{
    if (!bDevMockLogin)
    {
        UE_LOG(LogTemp, Log, TEXT("[DevLogin] bDevMockLogin=false，跳过开发期登录"));
        return;
    }

    if (bDevSessionStarted)
    {
        return;
    }

    if (NetworkManager == nullptr)
    {
        UE_LOG(LogTemp, Warning, TEXT("[DevLogin] NetworkManager 不可用，跳过开发期登录"));
        return;
    }

    if (!NetworkManager->IsGatewayEnabled())
    {
        UE_LOG(LogTemp, Warning, TEXT("[DevLogin] 网关未启用（ENDLESTOWER_WITH_PROTOBUF=0），跳过开发期登录"));
        return;
    }

    bDevSessionStarted = true;

    NetworkManager->SetOnStateChanged([this](bool bConnected, const FString& Reason)
    {
        if (bConnected)
        {
            UE_LOG(LogTemp, Log, TEXT("[DevLogin] 网关已连接，开始 auth 握手"));
            SendDevAuth();
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[DevLogin] 网关连接断开: %s"), *Reason);
        }
    });

    if (!NetworkManager->ConnectToGateway())
    {
        UE_LOG(LogTemp, Warning, TEXT("[DevLogin] ConnectToGateway 返回 false，检查 [Network] GatewayUrl 与 protobuf 开关"));
        bDevSessionStarted = false;
    }
}

void UEndlessTowerGameInstance::SendDevAuth()
{
    if (NetworkManager == nullptr)
    {
        return;
    }

    const FString Ticket = FString::Printf(TEXT("mock:%s"), *DevMockSteamId);
    UE_LOG(LogTemp, Log, TEXT("[DevLogin] 发送 auth 帧 ticket=%s"), *Ticket);

    NetworkManager->SendAuth(Ticket, [this](const FGatewayFrame& Frame)
    {
        if (Frame.Type == EGatewayFrameType::AuthOk)
        {
            UE_LOG(LogTemp, Log, TEXT("[DevLogin] auth_ok steam_id=%llu expires_in=%d mock_ticket=%d"),
                Frame.SteamId, Frame.ExpiresIn, Frame.bMockTicket ? 1 : 0);

            SetPlayerSteamID(Frame.SteamId);
            SetIsLoggedIn(true);

            if (UIManager)
            {
                UIManager->ShowSuccess(TEXT("网关登录成功"));
            }

            RequestPlayerSnapshot(Frame.SteamId);

            // 服务端爬塔：拿到 steam_id 后按 GetTowerProgress → GenerateFloor 拉第一层参数
            if (TowerManager)
            {
                TowerManager->StartServerTower(Frame.SteamId);
            }

            return;
        }

        UE_LOG(LogTemp, Error, TEXT("[DevLogin] 登录失败 code=%d message=%s"), Frame.Code, *Frame.Message);
        if (UIManager)
        {
            UIManager->ShowError(FString::Printf(TEXT("网关登录失败 %d %s"),
                Frame.Code, *ETGatewayErrorCode::GetErrorMessage(Frame.Code)));
        }
    });
}

void UEndlessTowerGameInstance::RefreshPlayerSnapshotFromGateway()
{
    if (!bIsLoggedIn || PlayerSteamID == 0)
    {
        UE_LOG(LogTemp, Log, TEXT("[DevLogin] 尚未登录，跳过玩家快照刷新"));
        return;
    }

    RequestPlayerSnapshot(PlayerSteamID);
}

void UEndlessTowerGameInstance::RequestPlayerSnapshot(uint64 SteamId)
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr)
    {
        return;
    }

    // ---- ItemService.GetCurrency ----
    ItemService::GetCurrencyRequest CurrencyRequest;
    CurrencyRequest.set_steam_id(SteamId);

    std::string CurrencyBytes;
    CurrencyRequest.SerializeToString(&CurrencyBytes);

    TArray<uint8> CurrencyPayload;
    CurrencyPayload.Append(reinterpret_cast<const uint8*>(CurrencyBytes.data()), static_cast<int32>(CurrencyBytes.size()));

    FItemClient* ItemClient = NetworkManager->GetItemClient();
    if (ItemClient)
    {
        ItemClient->GetCurrency(CurrencyPayload, [this](const FGatewayFrame& Frame)
        {
            if (Frame.Type == EGatewayFrameType::Error)
            {
                ReportGatewayFailure(TEXT("GetCurrency"), Frame);
                return;
            }

            ItemService::GetCurrencyResponse Response;
            if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
            {
                UE_LOG(LogTemp, Error, TEXT("[DevLogin] GetCurrency 响应反序列化失败（%d 字节）"), Frame.Payload.Num());
                if (UIManager)
                {
                    UIManager->ShowError(TEXT("GetCurrency 响应解析失败"));
                }
                return;
            }

            if (Response.error_code() != 0)
            {
                UE_LOG(LogTemp, Warning, TEXT("[DevLogin] GetCurrency 业务错误 %d（%s）"),
                    Response.error_code(), *ETErrorCode::GetErrorMessage(Response.error_code()));
                if (UIManager)
                {
                    UIManager->ShowError(FString::Printf(TEXT("GetCurrency 失败 %d"), Response.error_code()));
                }
                return;
            }

            int64 Gold = 0;
            bool bFoundGold = false;
            for (int32 Index = 0; Index < Response.balances_size(); ++Index)
            {
                const ItemService::CurrencyBalance& Balance = Response.balances(Index);
                if (Balance.currency_type() == "gold")
                {
                    Gold = static_cast<int64>(Balance.amount());
                    bFoundGold = true;
                    break;
                }
            }
            if (!bFoundGold && Response.balances_size() > 0)
            {
                Gold = static_cast<int64>(Response.balances(0).amount());
            }

            DevGold = Gold;
            UE_LOG(LogTemp, Log, TEXT("[DevLogin] GetCurrency OK gold=%lld balances=%d version=%llu"),
                Gold, Response.balances_size(), static_cast<unsigned long long>(Response.version()));
            RefreshProgressHUD();
        });
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[DevLogin] ItemClient 不可用，跳过 GetCurrency"));
    }

    // ---- CharacterGrowthService.GetPlayerInfo ----
    CharacterGrowthService::GetPlayerInfoRequest InfoRequest;
    InfoRequest.set_steam_id(SteamId);

    std::string InfoBytes;
    InfoRequest.SerializeToString(&InfoBytes);

    TArray<uint8> InfoPayload;
    InfoPayload.Append(reinterpret_cast<const uint8*>(InfoBytes.data()), static_cast<int32>(InfoBytes.size()));

    FCharacterGrowthClient* GrowthClient = NetworkManager->GetCharacterGrowthClient();
    if (GrowthClient)
    {
        GrowthClient->GetPlayerInfo(InfoPayload, [this](const FGatewayFrame& Frame)
        {
            if (Frame.Type == EGatewayFrameType::Error)
            {
                ReportGatewayFailure(TEXT("GetPlayerInfo"), Frame);
                return;
            }

            CharacterGrowthService::GetPlayerInfoResponse Response;
            if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
            {
                UE_LOG(LogTemp, Error, TEXT("[DevLogin] GetPlayerInfo 响应反序列化失败（%d 字节）"), Frame.Payload.Num());
                if (UIManager)
                {
                    UIManager->ShowError(TEXT("GetPlayerInfo 响应解析失败"));
                }
                return;
            }

            if (Response.error_code() != 0)
            {
                UE_LOG(LogTemp, Warning, TEXT("[DevLogin] GetPlayerInfo 业务错误 %d（%s）"),
                    Response.error_code(), *ETErrorCode::GetErrorMessage(Response.error_code()));
                if (UIManager)
                {
                    UIManager->ShowError(FString::Printf(TEXT("GetPlayerInfo 失败 %d"), Response.error_code()));
                }
                return;
            }

            DevLevel = static_cast<int32>(Response.base_level());
            UE_LOG(LogTemp, Log, TEXT("[DevLogin] GetPlayerInfo OK steam_id=%llu base_level=%d season_level=%d points=%d"),
                static_cast<unsigned long long>(Response.steam_id()), DevLevel,
                Response.season_level(), Response.available_points());
            RefreshProgressHUD();
        });
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[DevLogin] CharacterGrowthClient 不可用，跳过 GetPlayerInfo"));
    }
#else
    UE_LOG(LogTemp, Log, TEXT("[DevLogin] protobuf 未启用，跳过 RPC（steam_id=%llu）"), static_cast<unsigned long long>(SteamId));
#endif
}

void UEndlessTowerGameInstance::RefreshProgressHUD()
{
    if (UIManager == nullptr)
    {
        return;
    }

    UIManager->UpdateProgressHUD(DevGold, DevLevel);
}

void UEndlessTowerGameInstance::ReportGatewayFailure(const TCHAR* What, const FGatewayFrame& Frame)
{
    const FString Message = ETGatewayErrorCode::GetErrorMessage(Frame.Code);
    UE_LOG(LogTemp, Error, TEXT("[DevLogin] %s 网关错误 %d（%s）"), What, Frame.Code, *Message);

    if (UIManager)
    {
        UIManager->ShowError(FString::Printf(TEXT("%s 网关错误 %d %s"), What, Frame.Code, *Message));
    }
}