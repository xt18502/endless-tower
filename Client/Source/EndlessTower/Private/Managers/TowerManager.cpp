#include "Managers/TowerManager.h"

#include "EndlessTowerGameInstance.h"
#include "HAL/PlatformTime.h"
#include "Managers/NetworkManager.h"
#include "Managers/UIManager.h"
#include "Network/ClientErrorCodes.h"
#include "Network/GatewayEnvelope.h"
#include "Network/ServiceClients.h"
#include "ProtoGenSupport/EndlessTowerProto.h"

namespace
{
    /** 服务端回包缺字段时的兜底值：避免铺出 0 房间 / 0 假人的空层 */
    constexpr int32 DefaultRoomCount = 3;
    constexpr int32 DefaultMonsterBudget = 3;

    /** 服务端没下发种子时的本地回退种子（与服务端模式无关，仅用于占位层） */
    constexpr int32 DefaultFloorSeed = 20261219;
}

#if ENDLESTOWER_WITH_PROTOBUF
namespace
{
    /** 客户端 PCG 规则版本：变化则服务端下发的种子失效（4008） */
    constexpr uint32 TowerPcgVersion = 1;

    template <typename TMessage>
    TArray<uint8> SerializeTowerProto(const TMessage& Message)
    {
        std::string Bytes;
        Message.SerializeToString(&Bytes);

        TArray<uint8> Payload;
        Payload.Append(reinterpret_cast<const uint8*>(Bytes.data()), static_cast<int32>(Bytes.size()));
        return Payload;
    }
}
#endif

bool UTowerManager::Initialize()
{
    // Initialize default progress
    TowerProgress.CurrentFloor = 1;
    TowerProgress.HighestFloor = 0;
    TowerProgress.TotalPlayTime = 0;
    TowerProgress.TotalDefeats = 0;
    TowerProgress.LastSaveTime = FDateTime::Now().ToUnixTimestamp();
    TowerProgress.bInProgress = false;

    UE_LOG(LogTemp, Log, TEXT("TowerManager initialized"));
    return true;
}

void UTowerManager::Shutdown()
{
    SaveProgress();
    UE_LOG(LogTemp, Log, TEXT("TowerManager shutdown"));
}

void UTowerManager::SetTowerProgress(const FPlayerTowerProgress& Progress)
{
    TowerProgress = Progress;
    UE_LOG(LogTemp, Log, TEXT("Tower progress set: Current=%d, Highest=%d"), 
           TowerProgress.CurrentFloor, TowerProgress.HighestFloor);
}

FPlayerTowerProgress UTowerManager::GetTowerProgress() const
{
    return TowerProgress;
}

void UTowerManager::UpdateCurrentFloor(int32 NewFloor)
{
    TowerProgress.CurrentFloor = NewFloor;
    UpdateHighestFloor(NewFloor);
    UE_LOG(LogTemp, Log, TEXT("Current floor updated to: %d"), NewFloor);
}

void UTowerManager::UpdateHighestFloor(int32 NewFloor)
{
    if (NewFloor > TowerProgress.HighestFloor)
    {
        TowerProgress.HighestFloor = NewFloor;
        UE_LOG(LogTemp, Log, TEXT("Highest floor updated to: %d"), NewFloor);
    }
}

FFloorLayout UTowerManager::GenerateFloor(int32 FloorNumber, const TArray<FString>& PlayerTags)
{
    FFloorLayout Layout;
    Layout.FloorNumber = FloorNumber;
    Layout.Type = GetFloorType(FloorNumber);
    Layout.Difficulty = CalculateDifficulty(FloorNumber);
    Layout.RecommendedPower = Layout.Difficulty * 100;

    // Generate room count based on floor type
    switch (Layout.Type)
    {
    case EFloorType::Normal:
        Layout.RoomCount = FMath::RandRange(3, 5);
        break;
    case EFloorType::Elite:
        Layout.RoomCount = FMath::RandRange(4, 6);
        break;
    case EFloorType::Boss:
        Layout.RoomCount = FMath::RandRange(5, 8);
        break;
    }

    // Generate monsters and items
    int32 MonsterCount = Layout.Type == EFloorType::Boss ? 1 : 
                         (Layout.Type == EFloorType::Elite ? 3 : 5 + FloorNumber / 10);
    int32 ItemCount = Layout.Type == EFloorType::Boss ? 5 : 
                      (Layout.Type == EFloorType::Elite ? 3 : 2);

    Layout.MonsterIDs = GenerateMonsterList(FloorNumber, MonsterCount);
    Layout.ItemIDs = GenerateItemList(FloorNumber, ItemCount);

    UE_LOG(LogTemp, Log, TEXT("Generated floor %d (Type: %d, Rooms: %d, Difficulty: %d)"),
           FloorNumber, static_cast<int32>(Layout.Type), Layout.RoomCount, Layout.Difficulty);

    return Layout;
}

EFloorType UTowerManager::GetFloorType(int32 FloorNumber) const
{
    if (FloorNumber % BossInterval == 0)
    {
        return EFloorType::Boss;
    }
    if (FloorNumber % EliteInterval == 0)
    {
        return EFloorType::Elite;
    }
    return EFloorType::Normal;
}

void UTowerManager::CompleteFloor(int32 FloorNumber, bool Victory)
{
    if (Victory)
    {
        UpdateCurrentFloor(FloorNumber + 1);
        int32 ExpReward = CalculateExpReward(FloorNumber, GetFloorType(FloorNumber));
        int32 GoldReward = CalculateGoldReward(FloorNumber, GetFloorType(FloorNumber));

        UE_LOG(LogTemp, Log, TEXT("Floor %d completed: Exp=%d, Gold=%d"), FloorNumber, ExpReward, GoldReward);
    }
    else
    {
        TowerProgress.TotalDefeats++;
        UE_LOG(LogTemp, Log, TEXT("Floor %d failed, total defeats: %d"), FloorNumber, TowerProgress.TotalDefeats);
    }

    TowerProgress.LastSaveTime = FDateTime::Now().ToUnixTimestamp();
    SaveProgress();
}

int32 UTowerManager::CalculateExpReward(int32 FloorNumber, EFloorType Type) const
{
    int32 BaseReward = BaseExpReward * FloorNumber;
    switch (Type)
    {
    case EFloorType::Boss:
        return BaseReward * 3;
    case EFloorType::Elite:
        return BaseReward * 2;
    default:
        return BaseReward;
    }
}

int32 UTowerManager::CalculateGoldReward(int32 FloorNumber, EFloorType Type) const
{
    int32 BaseReward = BaseGoldReward * FloorNumber;
    switch (Type)
    {
    case EFloorType::Boss:
        return BaseReward * 3;
    case EFloorType::Elite:
        return BaseReward * 2;
    default:
        return BaseReward;
    }
}

void UTowerManager::SaveProgress()
{
    // TODO: Implement save to file or Steam cloud
    UE_LOG(LogTemp, Log, TEXT("Tower progress saved"));
}

void UTowerManager::LoadProgress()
{
    // TODO: Implement load from file or Steam cloud
    UE_LOG(LogTemp, Log, TEXT("Tower progress loaded"));
}

int32 UTowerManager::CalculateDifficulty(int32 FloorNumber) const
{
    return (FloorNumber / 10) + 1;
}

TArray<int32> UTowerManager::GenerateMonsterList(int32 FloorNumber, int32 Count) const
{
    TArray<int32> Monsters;
    for (int32 i = 0; i < Count; i++)
    {
        int32 MonsterID = 1000 + (FloorNumber * 10) + FMath::RandRange(0, 9);
        Monsters.Add(MonsterID);
    }
    return Monsters;
}

TArray<int32> UTowerManager::GenerateItemList(int32 FloorNumber, int32 Count) const
{
    TArray<int32> Items;
    for (int32 i = 0; i < Count; i++)
    {
        int32 ItemID = 2000 + (FloorNumber * 5) + FMath::RandRange(0, 4);
        Items.Add(ItemID);
    }
    return Items;
}

// ============================================================================
// 服务端驱动爬塔（bUseServerTower=True）
// 凭据链：GetTowerProgress → GenerateFloor → ReportFloorLayout → BeginCombat
//        → SubmitCombatResult → CompleteFloor(settlement_id) → 下一层
// ============================================================================

void UTowerManager::SetNetworkManager(UNetworkManager* InNetworkManager)
{
    NetworkManager = InNetworkManager;
}

void UTowerManager::SetUIManager(UUIManager* InUIManager)
{
    UIManager = InUIManager;
}

void UTowerManager::SetGameInstance(UEndlessTowerGameInstance* InGameInstance)
{
    GameInstance = InGameInstance;
}

void UTowerManager::SetServerDriven(bool bEnabled)
{
    bServerDriven = bEnabled;
    bFloorBlocked = false;
    bAwaitingLayoutReport = false;
    bCombatInFlight = false;
    LayoutDigest.Reset();
    CombatId.Reset();

    UE_LOG(LogTemp, Log, TEXT("[Tower] 爬塔模式：%s"), bServerDriven ? TEXT("服务端驱动") : TEXT("本地占位"));
}

void UTowerManager::OnFloorReady(TFunction<void(const FTowerFloorParams&)> InHandler)
{
    FloorReadyHandler = MoveTemp(InHandler);
}

void UTowerManager::StartServerTower(uint64 InSteamId)
{
    if (!bServerDriven)
    {
        UE_LOG(LogTemp, Log, TEXT("[Tower] 本地模式，忽略 StartServerTower"));
        return;
    }

    ServerSteamId = InSteamId;
    if (ServerSteamId == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[Tower] steam_id 为 0（尚未登录），跳过服务端爬塔"));
        ReportServerUnavailable(TEXT("尚未登录（steam_id=0）"));
        return;
    }

#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr || !NetworkManager->IsGatewayEnabled())
    {
        if (!bLoggedServerDisabled)
        {
            bLoggedServerDisabled = true;
            UE_LOG(LogTemp, Warning, TEXT("[Tower] 网关不可用，服务端爬塔停用（检查 bEnableProtobuf 与 [Network] GatewayUrl）"));
        }
        ReportServerUnavailable(TEXT("网关不可用（protobuf 未启用或未连接）"));
        return;
    }

    UE_LOG(LogTemp, Log, TEXT("[Tower] 服务端爬塔启动 steam_id=%llu"), static_cast<unsigned long long>(ServerSteamId));
    RequestProgress();
#else
    if (!bLoggedServerDisabled)
    {
        bLoggedServerDisabled = true;
        UE_LOG(LogTemp, Warning, TEXT("[Tower] ENDLESTOWER_WITH_PROTOBUF=0，服务端爬塔停用（客户端保持本地塔层）"));
    }
    ReportServerUnavailable(TEXT("ENDLESTOWER_WITH_PROTOBUF=0（编译开关未开）"));
#endif
}

void UTowerManager::SetServerFailureHandler(TFunction<void(const FString&)> InHandler)
{
    ServerFailureHandler = MoveTemp(InHandler);
}

void UTowerManager::ReportServerUnavailable(const FString& Reason)
{
    UE_LOG(LogTemp, Warning, TEXT("[Tower] 服务端链路不可用：%s"), *Reason);

    if (ServerFailureHandler)
    {
        ServerFailureHandler(Reason);
    }
}

void UTowerManager::RequestProgress()
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr)
    {
        return;
    }

    FTowerClimbClient* TowerClient = NetworkManager->GetTowerClimbClient();
    if (TowerClient == nullptr)
    {
        UE_LOG(LogTemp, Error, TEXT("[Tower] TowerClimbClient 不可用"));
        return;
    }

    TowerClimbService::GetTowerProgressRequest Request;
    Request.set_steam_id(ServerSteamId);

    UE_LOG(LogTemp, Log, TEXT("[Tower] → GetTowerProgress steam_id=%llu"), static_cast<unsigned long long>(ServerSteamId));

    TowerClient->GetTowerProgress(SerializeTowerProto(Request), [this](const FGatewayFrame& Frame)
    {
        if (Frame.Type == EGatewayFrameType::Error)
        {
            HandleGatewayError(TEXT("GetTowerProgress"), Frame);
            ReportServerUnavailable(FString::Printf(TEXT("GetTowerProgress 网关错误 %d"), Frame.Code));
            // 拉不到进度也继续请求第 1 层，由服务端判定 4007/-9
            RequestGenerateFloor(1);
            return;
        }

        TowerClimbService::GetTowerProgressResponse Response;
        if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
        {
            UE_LOG(LogTemp, Error, TEXT("[Tower] GetTowerProgress 响应解析失败（%d 字节）"), Frame.Payload.Num());
            Notify(TEXT("GetTowerProgress 响应解析失败"), true);
            ReportServerUnavailable(TEXT("GetTowerProgress 响应解析失败"));
            RequestGenerateFloor(1);
            return;
        }

        if (Response.error_code() != 0)
        {
            HandleBusinessError(TEXT("GetTowerProgress"), Response.error_code());
            RequestGenerateFloor(1);
            return;
        }

        const int32 Current = Response.current_floor() > 0 ? static_cast<int32>(Response.current_floor()) : 1;
        ServerFloor = Current;

        TowerProgress.CurrentFloor = Current;
        TowerProgress.HighestFloor = static_cast<int32>(Response.highest_floor());
        TowerProgress.TotalPlayTime = static_cast<int64>(Response.total_play_time());
        TowerProgress.TotalDefeats = static_cast<int32>(Response.total_defeats());
        TowerProgress.bInProgress = Response.in_progress();

        UE_LOG(LogTemp, Log, TEXT("[Tower] GetTowerProgress OK current=%d highest=%d defeats=%d in_progress=%d"),
            Current, TowerProgress.HighestFloor, TowerProgress.TotalDefeats, Response.in_progress() ? 1 : 0);

        RequestGenerateFloor(ServerFloor);
    });
#endif
}

void UTowerManager::RequestGenerateFloor(int32 FloorNumber)
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr)
    {
        return;
    }

    FTowerClimbClient* TowerClient = NetworkManager->GetTowerClimbClient();
    if (TowerClient == nullptr)
    {
        return;
    }

    const int32 TargetFloor = FMath::Max(1, FloorNumber);
    ServerFloor = TargetFloor;

    TowerClimbService::GenerateFloorRequest Request;
    Request.set_steam_id(ServerSteamId);
    Request.set_floor_number(static_cast<uint32>(TargetFloor));
    Request.set_pcg_version(TowerPcgVersion);
    // 注意：std::string 字段不能塞 TEXT()（MSVC 下 wchar_t* 无法转换）
    Request.set_client_version("0.1.0-dev");

    UE_LOG(LogTemp, Log, TEXT("[Tower] → GenerateFloor floor=%d pcg_version=%u client_version=0.1.0-dev steam_id=%llu"),
        TargetFloor, TowerPcgVersion, static_cast<unsigned long long>(ServerSteamId));

    TowerClient->GenerateFloor(SerializeTowerProto(Request), [this](const FGatewayFrame& Frame)
    {
        if (Frame.Type == EGatewayFrameType::Error)
        {
            HandleGatewayError(TEXT("GenerateFloor"), Frame);
            ReportServerUnavailable(FString::Printf(TEXT("GenerateFloor 网关错误 %d"), Frame.Code));
            return;
        }

        TowerClimbService::GenerateFloorResponse Response;
        if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
        {
            UE_LOG(LogTemp, Error, TEXT("[Tower] GenerateFloor 响应解析失败（%d 字节）"), Frame.Payload.Num());
            Notify(TEXT("楼层参数解析失败"), true);
            ReportServerUnavailable(TEXT("GenerateFloor 响应解析失败"));
            return;
        }

        if (Response.error_code() != 0)
        {
            HandleBusinessError(TEXT("GenerateFloor"), Response.error_code());
            ReportServerUnavailable(FString::Printf(TEXT("GenerateFloor 业务错误 %d"), Response.error_code()));
            return;
        }

        FTowerFloorParams Params;
        Params.FloorNumber = static_cast<int32>(Response.floor_number());
        Params.FloorType = static_cast<int32>(Response.floor_type());
        Params.FloorSeed = static_cast<int32>(Response.floor_seed());
        Params.RoomCount = static_cast<int32>(Response.room_count());
        Params.MonsterBudget = static_cast<int32>(Response.monster_budget());
        Params.EliteCount = static_cast<int32>(Response.elite_count());
        Params.BossId = static_cast<int32>(Response.boss_id());
        Params.Difficulty = static_cast<int32>(Response.difficulty());
        Params.EnvironmentId = static_cast<int32>(Response.environment_id());
        Params.RecommendedPower = static_cast<int32>(Response.recommended_power());
        Params.PcgVersion = static_cast<int32>(Response.pcg_version());
        Params.DifficultyDelta = Response.difficulty_delta();
        Params.ParamsDigest = UTF8_TO_TCHAR(Response.params_digest().c_str());

        for (int32 Index = 0; Index < Response.monster_pool_size(); ++Index)
        {
            Params.MonsterPool.Add(static_cast<int32>(Response.monster_pool(Index)));
        }
        for (int32 Index = 0; Index < Response.item_pool_size(); ++Index)
        {
            Params.ItemPool.Add(static_cast<int32>(Response.item_pool(Index)));
        }

        if (Params.FloorNumber <= 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] GenerateFloor 未下发 floor_number，按请求层 %d 处理"), ServerFloor);
            Params.FloorNumber = ServerFloor;
        }

        if (Params.FloorSeed == 0)
        {
            Params.FloorSeed = DefaultFloorSeed + Params.FloorNumber * 7919;
            UE_LOG(LogTemp, Warning, TEXT("[Tower] GenerateFloor 未下发 floor_seed（0/缺失），回退默认种子 %d"), Params.FloorSeed);
        }

        if (Params.RoomCount <= 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] GenerateFloor 未下发 room_count（0/缺失），使用默认 %d 间房"), DefaultRoomCount);
            Params.RoomCount = DefaultRoomCount;
        }

        if (Params.MonsterBudget <= 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] GenerateFloor 未下发 monster_budget（0/缺失），使用默认 %d 只怪"), DefaultMonsterBudget);
            Params.MonsterBudget = DefaultMonsterBudget;
        }

        if (Params.MonsterPool.Num() == 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] GenerateFloor 未下发 monster_pool，怪物 id 用层号派生占位值"));
        }

        if (!Params.IsValid())
        {
            UE_LOG(LogTemp, Error, TEXT("[Tower] GenerateFloor 回包参数非法（floor=%d seed=%d）"),
                Params.FloorNumber, Params.FloorSeed);
            Notify(TEXT("楼层参数非法"), true);
            ReportServerUnavailable(TEXT("GenerateFloor 回包参数非法"));
            return;
        }

        ServerFloor = Params.FloorNumber;
        ServerFloorParams = Params;
        LayoutDigest.Reset();
        ServerMonsterIds.Reset();
        bFloorBlocked = false;
        bAwaitingLayoutReport = false;

        UE_LOG(LogTemp, Log, TEXT("[Tower] GenerateFloor OK error_code=%d floor=%d type=%d seed=%d rooms=%d budget=%d pool=%d difficulty=%d(%+d%%) digest=%s pcg=%d"),
            Response.error_code(), Params.FloorNumber, Params.FloorType, Params.FloorSeed, Params.RoomCount, Params.MonsterBudget,
            Params.MonsterPool.Num(), Params.Difficulty, Params.DifficultyDelta, *Params.ParamsDigest, Params.PcgVersion);

        if (FloorReadyHandler)
        {
            FloorReadyHandler(Params);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] GenerateFloor 已返回，但 GameMode 未注册 OnFloorReady，未铺层"));
        }
    });
#else
    UE_LOG(LogTemp, Log, TEXT("[Tower] protobuf 未启用，跳过 GenerateFloor（floor=%d）"), FloorNumber);
#endif
}

void UTowerManager::SetLayoutDigest(const FString& InDigest, const TArray<int32>& InMonsterIds)
{
    LayoutDigest = InDigest;
    ServerMonsterIds = InMonsterIds;

    UE_LOG(LogTemp, Log, TEXT("[Tower] 第 %d 层布局摘要已回填：%s（怪物 %d 只）"),
        ServerFloor, *LayoutDigest, ServerMonsterIds.Num());

    if (!bServerDriven)
    {
        return;
    }

    ReportLayout();
}

void UTowerManager::ReportLayout()
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr || LayoutDigest.IsEmpty() || ServerFloorParams.FloorSeed == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[Tower] ReportFloorLayout 前置条件不足（digest=%s seed=%d）"),
            *LayoutDigest, ServerFloorParams.FloorSeed);
        return;
    }

    if (bAwaitingLayoutReport)
    {
        return;
    }

    FTowerClimbClient* TowerClient = NetworkManager->GetTowerClimbClient();
    if (TowerClient == nullptr)
    {
        return;
    }

    TowerClimbService::ReportFloorLayoutRequest Request;
    Request.set_steam_id(ServerSteamId);
    Request.set_floor_number(static_cast<uint32>(ServerFloor));
    Request.set_floor_seed(static_cast<uint32>(ServerFloorParams.FloorSeed));
    Request.set_layout_digest(TCHAR_TO_UTF8(*LayoutDigest));

    UE_LOG(LogTemp, Log, TEXT("[Tower] → ReportFloorLayout floor=%d seed=%d digest=%s"),
        ServerFloor, ServerFloorParams.FloorSeed, *LayoutDigest);

    bAwaitingLayoutReport = true;

    TowerClient->ReportFloorLayout(SerializeTowerProto(Request), [this](const FGatewayFrame& Frame)
    {
        bAwaitingLayoutReport = false;

        if (Frame.Type == EGatewayFrameType::Error)
        {
            HandleGatewayError(TEXT("ReportFloorLayout"), Frame);
            return;
        }

        TowerClimbService::ReportFloorLayoutResponse Response;
        if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
        {
            UE_LOG(LogTemp, Error, TEXT("[Tower] ReportFloorLayout 响应解析失败（%d 字节）"), Frame.Payload.Num());
            Notify(TEXT("ReportFloorLayout 响应解析失败"), true);
            return;
        }

        if (Response.error_code() == ETErrorCode::FLOOR_SEED_EXPIRED)
        {
            // 4008：种子过期或参数已失效，整层作废，重新向服务端要参数
            bFloorBlocked = true;
            HandleBusinessError(TEXT("ReportFloorLayout"), Response.error_code());
            RequestGenerateFloor(ServerFloor);
            return;
        }

        if (Response.error_code() != 0)
        {
            HandleBusinessError(TEXT("ReportFloorLayout"), Response.error_code());
            return;
        }

        UE_LOG(LogTemp, Log, TEXT("[Tower] 第 %d 层布局已登记 %s"), ServerFloor, *LayoutDigest);
        SaveServerProgress(ServerFloor);
    });
#endif
}

void UTowerManager::EnterPortalServer()
{
    if (!bServerDriven)
    {
        return;
    }

    if (bCombatInFlight)
    {
        UE_LOG(LogTemp, Log, TEXT("[Tower] 战斗结算进行中，忽略传送门"));
        return;
    }

    if (bAwaitingLayoutReport)
    {
        Notify(TEXT("布局正在登记，请稍候"), false);
        return;
    }

    if (bFloorBlocked || LayoutDigest.IsEmpty() || ServerFloorParams.FloorSeed == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[Tower] 本层凭据不完整（blocked=%d digest=%s seed=%d），重新申请参数"),
            bFloorBlocked ? 1 : 0, *LayoutDigest, ServerFloorParams.FloorSeed);
        RequestGenerateFloor(ServerFloor);
        return;
    }

    bCombatInFlight = true;
    CombatStartSeconds = FPlatformTime::Seconds();

    BeginCombat();
}

void UTowerManager::BeginCombat()
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr)
    {
        bCombatInFlight = false;
        return;
    }

    if (ServerFloorParams.ParamsDigest.IsEmpty() || ServerFloorParams.FloorSeed == 0)
    {
        bCombatInFlight = false;
        UE_LOG(LogTemp, Error, TEXT("[Tower] params_digest/floor_seed 缺失，无法 BeginCombat"));
        RequestGenerateFloor(ServerFloor);
        return;
    }

    FCombatClient* CombatClient = NetworkManager->GetCombatClient();
    if (CombatClient == nullptr)
    {
        bCombatInFlight = false;
        return;
    }

    CombatService::BeginCombatRequest Request;
    Request.set_steam_id(ServerSteamId);
    Request.set_floor_number(static_cast<uint32>(ServerFloor));
    Request.set_floor_seed(static_cast<uint32>(ServerFloorParams.FloorSeed));
    Request.set_params_digest(TCHAR_TO_UTF8(*ServerFloorParams.ParamsDigest));
    Request.set_difficulty(static_cast<uint32>(FMath::Max(0, ServerFloorParams.Difficulty)));
    Request.set_pcg_version(static_cast<uint32>(FMath::Max<int32>(0, ServerFloorParams.PcgVersion)));

    UE_LOG(LogTemp, Log, TEXT("[Tower] → BeginCombat floor=%d seed=%d params_digest=%s difficulty=%d pcg=%d"),
        ServerFloor, ServerFloorParams.FloorSeed, *ServerFloorParams.ParamsDigest,
        ServerFloorParams.Difficulty, ServerFloorParams.PcgVersion);

    CombatClient->BeginCombat(SerializeTowerProto(Request), [this](const FGatewayFrame& Frame)
    {
        if (Frame.Type == EGatewayFrameType::Error)
        {
            bCombatInFlight = false;
            HandleGatewayError(TEXT("BeginCombat"), Frame);
            return;
        }

        CombatService::BeginCombatResponse Response;
        if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
        {
            bCombatInFlight = false;
            UE_LOG(LogTemp, Error, TEXT("[Tower] BeginCombat 响应解析失败（%d 字节）"), Frame.Payload.Num());
            return;
        }

        if (Response.error_code() == ETErrorCode::COMBAT_PARAM_MISMATCH)
        {
            // 4001：参数与服务端下发不一致（客户端改过种子/参数），重新走 GenerateFloor
            bCombatInFlight = false;
            bFloorBlocked = true;
            HandleBusinessError(TEXT("BeginCombat"), Response.error_code());
            RequestGenerateFloor(ServerFloor);
            return;
        }

        if (Response.error_code() != 0)
        {
            bCombatInFlight = false;
            HandleBusinessError(TEXT("BeginCombat"), Response.error_code());
            return;
        }

        CombatId = UTF8_TO_TCHAR(Response.combat_id().c_str());
        if (CombatId.IsEmpty())
        {
            bCombatInFlight = false;
            UE_LOG(LogTemp, Error, TEXT("[Tower] BeginCombat 成功但 combat_id 为空，放弃提交"));
            Notify(TEXT("战斗初始化异常（combat_id 为空）"), true);
            return;
        }

        UE_LOG(LogTemp, Log, TEXT("[Tower] BeginCombat OK combat_id=%s expire_at=%llu"),
            *CombatId, static_cast<unsigned long long>(Response.expire_at()));

        SubmitCombatResult();
    });
#endif
}

void UTowerManager::SubmitCombatResult()
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr || CombatId.IsEmpty())
    {
        bCombatInFlight = false;
        return;
    }

    FCombatClient* CombatClient = NetworkManager->GetCombatClient();
    if (CombatClient == nullptr)
    {
        bCombatInFlight = false;
        return;
    }

    const double ElapsedSeconds = FPlatformTime::Seconds() - CombatStartSeconds;
    const uint32 DurationMs = static_cast<uint32>(FMath::Clamp(ElapsedSeconds * 1000.0, 1000.0, 30.0 * 60.0 * 1000.0));

    CombatService::SubmitCombatResultRequest Request;
    Request.set_steam_id(ServerSteamId);
    Request.set_combat_id(TCHAR_TO_UTF8(*CombatId));
    Request.set_floor_number(static_cast<uint32>(ServerFloor));
    Request.set_floor_seed(static_cast<uint32>(ServerFloorParams.FloorSeed));
    Request.set_victory(true);
    Request.set_is_retry(false);
    Request.set_duration_ms(DurationMs);
    // 原型阶段：每只假人折算 100 伤害，玩家未受伤
    Request.set_damage_dealt(static_cast<uint64>(FMath::Max(0, ServerMonsterIds.Num())) * 100ull);
    Request.set_damage_taken(0);
    Request.set_layout_digest(TCHAR_TO_UTF8(*LayoutDigest));
    for (const int32 MonsterId : ServerMonsterIds)
    {
        Request.add_defeated_monster_ids(static_cast<uint32>(MonsterId));
    }

    UE_LOG(LogTemp, Log, TEXT("[Tower] → SubmitCombatResult combat_id=%s floor=%d 怪物=%d duration=%ums digest=%s"),
        *CombatId, ServerFloor, ServerMonsterIds.Num(), DurationMs, *LayoutDigest);

    CombatClient->SubmitCombatResult(SerializeTowerProto(Request), [this](const FGatewayFrame& Frame)
    {
        if (Frame.Type == EGatewayFrameType::Error)
        {
            bCombatInFlight = false;
            HandleGatewayError(TEXT("SubmitCombatResult"), Frame);
            return;
        }

        CombatService::SubmitCombatResultResponse Response;
        if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
        {
            bCombatInFlight = false;
            UE_LOG(LogTemp, Error, TEXT("[Tower] SubmitCombatResult 响应解析失败（%d 字节）"), Frame.Payload.Num());
            return;
        }

        if (Response.error_code() == ETErrorCode::COMBAT_LAYOUT_MISMATCH)
        {
            // 4003：布局摘要与登记值不一致（本层被重新生成过），整层作废
            bCombatInFlight = false;
            bFloorBlocked = true;
            HandleBusinessError(TEXT("SubmitCombatResult"), Response.error_code());
            RequestGenerateFloor(ServerFloor);
            return;
        }

        if (Response.error_code() != 0)
        {
            bCombatInFlight = false;
            HandleBusinessError(TEXT("SubmitCombatResult"), Response.error_code());
            return;
        }

        const FString SettlementId = UTF8_TO_TCHAR(Response.settlement_id().c_str());
        UE_LOG(LogTemp, Log, TEXT("[Tower] SubmitCombatResult OK settlement_id=%s exp=%d currency=%d items=%d suspicious=%d"),
            *SettlementId, Response.exp_reward(), Response.currency_reward(), Response.items_size(), Response.suspicious() ? 1 : 0);

        if (SettlementId.IsEmpty())
        {
            bCombatInFlight = false;
            UE_LOG(LogTemp, Error, TEXT("[Tower] 结算成功但 settlement_id 为空，无法 CompleteFloor"));
            Notify(TEXT("结算凭据缺失，请重新挑战本层"), true);
            return;
        }

        CompleteFloorOnServer(SettlementId, 0);
    });
#endif
}

void UTowerManager::CompleteFloorOnServer(const FString& SettlementId, int32 Attempt)
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr)
    {
        bCombatInFlight = false;
        return;
    }

    FTowerClimbClient* TowerClient = NetworkManager->GetTowerClimbClient();
    if (TowerClient == nullptr)
    {
        bCombatInFlight = false;
        return;
    }

    TowerClimbService::CompleteFloorRequest Request;
    Request.set_steam_id(ServerSteamId);
    Request.set_floor_number(static_cast<uint32>(ServerFloor));
    Request.set_settlement_id(TCHAR_TO_UTF8(*SettlementId));
    Request.set_is_retry(false);

    const int32 ClearedFloor = ServerFloor;

    UE_LOG(LogTemp, Log, TEXT("[Tower] → CompleteFloor floor=%d settlement_id=%s attempt=%d"),
        ClearedFloor, *SettlementId, Attempt);

    TowerClient->CompleteFloor(SerializeTowerProto(Request), [this, SettlementId, ClearedFloor, Attempt](const FGatewayFrame& Frame)
    {
        if (Frame.Type == EGatewayFrameType::Error)
        {
            bCombatInFlight = false;
            HandleGatewayError(TEXT("CompleteFloor"), Frame);
            return;
        }

        TowerClimbService::CompleteFloorResponse Response;
        if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
        {
            bCombatInFlight = false;
            UE_LOG(LogTemp, Error, TEXT("[Tower] CompleteFloor 响应解析失败（%d 字节）"), Frame.Payload.Num());
            return;
        }

        // -5 发奖失败：结算凭据仍有效，用同一 settlement_id 重试一次
        if (Response.error_code() == ETErrorCode::RPC_ERROR && Attempt <= 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] CompleteFloor 发奖失败（-5），用同一 settlement_id 重试"));
            CompleteFloorOnServer(SettlementId, Attempt + 1);
            return;
        }

        if (Response.error_code() == ETErrorCode::SETTLEMENT_INVALID)
        {
            // 4010：结算凭据无效/未结算，需重新打本层
            bCombatInFlight = false;
            HandleBusinessError(TEXT("CompleteFloor"), Response.error_code());
            Notify(TEXT("结算凭据已失效，请重新挑战本层"), true);
            return;
        }

        if (Response.error_code() == ETErrorCode::FLOOR_NOT_UNLOCKED ||
            Response.error_code() == ETErrorCode::FLOOR_SEED_EXPIRED)
        {
            // 4007/4008：层未解锁或种子失效，重新向服务端申请参数
            bCombatInFlight = false;
            bFloorBlocked = true;
            HandleBusinessError(TEXT("CompleteFloor"), Response.error_code());
            RequestGenerateFloor(ClearedFloor);
            return;
        }

        if (Response.error_code() != 0)
        {
            bCombatInFlight = false;
            HandleBusinessError(TEXT("CompleteFloor"), Response.error_code());
            return;
        }

        bCombatInFlight = false;
        bFloorBlocked = false;

        const int32 NewFloor = Response.new_floor() > 0
            ? static_cast<int32>(Response.new_floor())
            : ClearedFloor + 1;

        ServerFloor = NewFloor;
        UpdateCurrentFloor(NewFloor);

        UE_LOG(LogTemp, Log, TEXT("[Tower] 第 %d 层通关：exp=%d items=%d，下一层 %d"),
            ClearedFloor, Response.exp_gained(), Response.items_gained_count(), NewFloor);

        Notify(FString::Printf(TEXT("第 %d 层通关：+%d 经验（下一层 %d）"), ClearedFloor, Response.exp_gained(), NewFloor), false);

        SaveServerProgress(NewFloor);
        RefreshPlayerSnapshot();
        RequestGenerateFloor(NewFloor);
    });
#endif
}

void UTowerManager::SaveServerProgress(int32 FloorNumber)
{
#if ENDLESTOWER_WITH_PROTOBUF
    if (NetworkManager == nullptr || ServerSteamId == 0)
    {
        return;
    }

    FTowerClimbClient* TowerClient = NetworkManager->GetTowerClimbClient();
    if (TowerClient == nullptr)
    {
        return;
    }

    TowerClimbService::SaveProgressRequest Request;
    Request.set_steam_id(ServerSteamId);
    Request.set_current_floor(static_cast<uint32>(FMath::Max(1, FloorNumber)));

    TowerClient->SaveProgress(SerializeTowerProto(Request), [](const FGatewayFrame& Frame)
    {
        if (Frame.Type == EGatewayFrameType::Error)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] SaveProgress 网关错误 %d"), Frame.Code);
            return;
        }

        TowerClimbService::SaveProgressResponse Response;
        if (!Response.ParseFromArray(Frame.Payload.GetData(), Frame.Payload.Num()))
        {
            return;
        }

        if (Response.error_code() != 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Tower] SaveProgress 业务错误 %d"), Response.error_code());
            return;
        }

        UE_LOG(LogTemp, Log, TEXT("[Tower] 进度已保存"));
    });
#else
    UE_LOG(LogTemp, Log, TEXT("[Tower] protobuf 未启用，跳过 SaveProgress（floor=%d）"), FloorNumber);
#endif
}

void UTowerManager::RefreshPlayerSnapshot()
{
    if (GameInstance == nullptr)
    {
        return;
    }

    GameInstance->RefreshPlayerSnapshotFromGateway();
}

void UTowerManager::HandleGatewayError(const TCHAR* What, const FGatewayFrame& Frame)
{
    bAwaitingLayoutReport = false;
    bCombatInFlight = false;

    const FString Message = ETGatewayErrorCode::GetErrorMessage(Frame.Code);
    UE_LOG(LogTemp, Error, TEXT("[Tower] %s 网关错误 %d（%s）"), What, Frame.Code, *Message);
    Notify(FString::Printf(TEXT("%s 网关错误 %d"), What, Frame.Code), true);
}

void UTowerManager::HandleBusinessError(const TCHAR* What, int32 Code)
{
    const FString Message = ETErrorCode::GetErrorMessage(Code);
    UE_LOG(LogTemp, Warning, TEXT("[Tower] %s 业务错误 %d（%s）"), What, Code, *Message);
    Notify(FString::Printf(TEXT("%s 失败 %d：%s"), What, Code, *Message), true);
}

void UTowerManager::Notify(const FString& Message, bool bError)
{
    if (UIManager == nullptr)
    {
        return;
    }

    if (bError)
    {
        UIManager->ShowError(Message);
    }
    else
    {
        UIManager->ShowSuccess(Message);
    }
}