#include "Managers/NetworkManager.h"

THIRD_PARTY_INCLUDES_START
#include "Network/GRPCChannel.h"

#include "anti_cheat.grpc.pb.h"
#include "character_growth.grpc.pb.h"
#include "cosmetic.grpc.pb.h"
#include "item.grpc.pb.h"
#include "season.grpc.pb.h"
#include "skill_system.grpc.pb.h"
#include "steam.grpc.pb.h"
#include "tower_climb.grpc.pb.h"
#include "trading.grpc.pb.h"
THIRD_PARTY_INCLUDES_END

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"

#include <memory>
#include <string>

namespace
{
    // 端口表：与服务端 Server/Config/service_config.json 一一对应，8001–8008。
    // 注意没有 8000：V2 起不存在聚合网关，客户端按服务直连各自端口。
    struct FServiceEndpoint
    {
        const TCHAR* Name;
        int32 Port;
    };

    const FServiceEndpoint ServiceEndpoints[] =
    {
        { TEXT("CharacterGrowthService"), 8001 },
        { TEXT("SkillSystemService"),     8002 },
        { TEXT("TowerClimbService"),      8003 },
        { TEXT("ItemService"),            8004 },
        { TEXT("SeasonService"),          8005 },
        { TEXT("CosmeticService"),        8006 },
        { TEXT("SteamService"),           8007 },
        { TEXT("AntiCheatService"),       8008 },
    };

    static_assert(UE_ARRAY_COUNT(ServiceEndpoints) == NumNetworkServices, "端口表必须与 ENetworkService 一一对应");

    int32 ServiceIndex(ENetworkService Service)
    {
        const int32 Index = static_cast<int32>(Service);
        return (Index >= 0 && Index < NumNetworkServices) ? Index : INDEX_NONE;
    }

    // channel 与 stub 都用 shared_ptr：后台线程的 RPC 任务需要独立持有它们，
    // 这样 NetworkManager 在调用飞行途中被销毁也不会悬垂。
    template <typename StubType>
    std::shared_ptr<StubType> MakeStubFromChannel(const std::shared_ptr<GRPCChannel>& Channel)
    {
        if (!Channel)
        {
            return nullptr;
        }
        return std::make_shared<StubType>(Channel->GetChannel());
    }
}

// 所有 channel 与 stub 集中在这里，避免生成的 proto 头文件被公共头包含。
struct UNetworkManager::FRpcClientState
{
    std::shared_ptr<GRPCChannel> Channels[NumNetworkServices];

    std::shared_ptr<CharacterGrowthService::CharacterGrowthService::Stub> CharacterGrowthStub;
    std::shared_ptr<SkillSystemService::SkillSystemService::Stub> SkillSystemStub;
    std::shared_ptr<TowerClimbService::TowerClimbService::Stub> TowerClimbStub;
    // MatchmakingService 与 TowerClimbService 同进程同端口（8003），共用一条 channel
    std::shared_ptr<TowerClimbService::MatchmakingService::Stub> MatchmakingStub;
    std::shared_ptr<ItemService::ItemService::Stub> ItemStub;
    std::shared_ptr<SeasonService::SeasonService::Stub> SeasonStub;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> CosmeticStub;
    std::shared_ptr<SteamService::SteamService::Stub> SteamStub;
    std::shared_ptr<AntiCheatService::AntiCheatService::Stub> AntiCheatStub;

    void Reset()
    {
        // 先释放 stub：stub 持有 channel 的 shared_ptr，顺序反了会导致底层连接不释放
        CharacterGrowthStub.reset();
        SkillSystemStub.reset();
        TowerClimbStub.reset();
        MatchmakingStub.reset();
        ItemStub.reset();
        SeasonStub.reset();
        CosmeticStub.reset();
        SteamStub.reset();
        AntiCheatStub.reset();

        for (std::shared_ptr<GRPCChannel>& Channel : Channels)
        {
            Channel.reset();
        }
    }
};

UNetworkManager::~UNetworkManager()
{
    Shutdown();
}

bool UNetworkManager::Initialize()
{
    ResetRpcState();
    ServerHost = TEXT("127.0.0.1");
    UE_LOG(LogTemp, Log, TEXT("[Network] NetworkManager 初始化完成，服务端地址默认 %s"), *GetServiceAddress(ENetworkService::CharacterGrowth));
    return true;
}

void UNetworkManager::Shutdown()
{
    Disconnect();
    UE_LOG(LogTemp, Log, TEXT("[Network] NetworkManager 关闭"));
}

bool UNetworkManager::ConnectToServer(const FString& InServerHost)
{
    const FString Host = InServerHost.TrimStartAndEnd();
    if (Host.IsEmpty())
    {
        UE_LOG(LogTemp, Error, TEXT("[Network] ConnectToServer 失败：主机地址为空"));
        return false;
    }

    // 端口由服务固定映射，这里拒绝 "host:port" 形式，避免又写成 localhost:8000
    if (Host.Contains(TEXT(":")))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[Network] ConnectToServer 失败：只传主机地址（当前 \"%s\"）。端口按服务映射 8001–8008，见 GetServicePort()"),
            *Host);
        return false;
    }

    Disconnect();

    ServerHost = Host;
    Rpc = new FRpcClientState();

    int32 ConnectedChannelCount = 0;
    for (int32 Index = 0; Index < NumNetworkServices; ++Index)
    {
        const ENetworkService Service = static_cast<ENetworkService>(Index);

        GRPCChannel::FConfig Config;
        Config.Target = TCHAR_TO_UTF8(*GetServiceAddress(Service));
        Config.ConnectTimeoutMs = 3000;
        Config.RequestTimeoutMs = 10000;

        std::shared_ptr<GRPCChannel> Channel = std::make_shared<GRPCChannel>();
        std::string Error;
        if (!Channel->Connect(Config, Error))
        {
            UE_LOG(LogTemp, Error, TEXT("[Network] %s (%s) 通道创建失败：%s"),
                *GetServiceName(Service), *GetServiceAddress(Service), UTF8_TO_TCHAR(Error.c_str()));
            continue;
        }

        Rpc->Channels[Index] = Channel;
        ++ConnectedChannelCount;
    }

    const bool bAllStubsCreated = CreateStubs();
    bConnected = (ConnectedChannelCount == NumNetworkServices) && bAllStubsCreated;

    UE_LOG(LogTemp, Log, TEXT("[Network] 已为 %d/%d 个服务建立 gRPC channel（主机 %s，端口 8001–8008）"),
        ConnectedChannelCount, NumNetworkServices, *ServerHost);

    return bConnected;
}

void UNetworkManager::Disconnect()
{
    if (Rpc)
    {
        Rpc->Reset();
        delete Rpc;
        Rpc = nullptr;
    }

    if (bConnected)
    {
        UE_LOG(LogTemp, Log, TEXT("[Network] 已断开与 %s 的连接"), *ServerHost);
    }
    bConnected = false;
}

bool UNetworkManager::IsConnected() const
{
    return bConnected && Rpc != nullptr;
}

bool UNetworkManager::IsServiceReady(ENetworkService Service) const
{
    const int32 Index = ServiceIndex(Service);
    if (!Rpc || Index == INDEX_NONE || !Rpc->Channels[Index])
    {
        return false;
    }
    return Rpc->Channels[Index]->GetState() == GRPCChannel::EState::Ready;
}

bool UNetworkManager::WaitForServiceReady(ENetworkService Service, int32 TimeoutMs)
{
    const int32 Index = ServiceIndex(Service);
    if (!Rpc || Index == INDEX_NONE || !Rpc->Channels[Index])
    {
        return false;
    }

    const bool bReady = Rpc->Channels[Index]->WaitForReady(TimeoutMs);
    if (!bReady)
    {
        UE_LOG(LogTemp, Warning, TEXT("[Network] %s (%s) 在 %d ms 内未就绪，当前状态 %s"),
            *GetServiceName(Service), *GetServiceAddress(Service), TimeoutMs,
            UTF8_TO_TCHAR(GRPCChannel::ToString(Rpc->Channels[Index]->GetState())));
    }
    return bReady;
}

int32 UNetworkManager::GetServicePort(ENetworkService Service)
{
    const int32 Index = ServiceIndex(Service);
    return Index == INDEX_NONE ? 0 : ServiceEndpoints[Index].Port;
}

FString UNetworkManager::GetServiceName(ENetworkService Service)
{
    const int32 Index = ServiceIndex(Service);
    return Index == INDEX_NONE ? FString(TEXT("Unknown")) : FString(ServiceEndpoints[Index].Name);
}

FString UNetworkManager::GetServiceAddress(ENetworkService Service) const
{
    const int32 Port = GetServicePort(Service);
    if (Port == 0)
    {
        return FString();
    }
    return FString::Printf(TEXT("%s:%d"), *ServerHost, Port);
}

FString UNetworkManager::GetServiceAddress(const FString& ServiceName) const
{
    for (int32 Index = 0; Index < NumNetworkServices; ++Index)
    {
        if (ServiceName.Equals(ServiceEndpoints[Index].Name, ESearchCase::IgnoreCase))
        {
            return GetServiceAddress(static_cast<ENetworkService>(Index));
        }
    }

    UE_LOG(LogTemp, Warning, TEXT("[Network] 未知服务名 \"%s\""), *ServiceName);
    return FString();
}

void UNetworkManager::ResetRpcState()
{
    if (Rpc)
    {
        Rpc->Reset();
        delete Rpc;
        Rpc = nullptr;
    }
    bConnected = false;
}

bool UNetworkManager::CreateStubs()
{
    if (!Rpc)
    {
        return false;
    }

    Rpc->CharacterGrowthStub = MakeStubFromChannel<CharacterGrowthService::CharacterGrowthService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::CharacterGrowth)]);
    Rpc->SkillSystemStub = MakeStubFromChannel<SkillSystemService::SkillSystemService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::SkillSystem)]);
    Rpc->TowerClimbStub = MakeStubFromChannel<TowerClimbService::TowerClimbService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)]);
    Rpc->MatchmakingStub = MakeStubFromChannel<TowerClimbService::MatchmakingService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)]);
    Rpc->ItemStub = MakeStubFromChannel<ItemService::ItemService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::Item)]);
    Rpc->SeasonStub = MakeStubFromChannel<SeasonService::SeasonService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::Season)]);
    Rpc->CosmeticStub = MakeStubFromChannel<CosmeticService::CosmeticService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)]);
    Rpc->SteamStub = MakeStubFromChannel<SteamService::SteamService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::Steam)]);
    Rpc->AntiCheatStub = MakeStubFromChannel<AntiCheatService::AntiCheatService::Stub>(
        Rpc->Channels[static_cast<int32>(ENetworkService::AntiCheat)]);

    const bool bAllCreated = Rpc->CharacterGrowthStub && Rpc->SkillSystemStub && Rpc->TowerClimbStub
        && Rpc->MatchmakingStub && Rpc->ItemStub && Rpc->SeasonStub && Rpc->CosmeticStub
        && Rpc->SteamStub && Rpc->AntiCheatStub;

    if (!bAllCreated)
    {
        UE_LOG(LogTemp, Error, TEXT("[Network] 部分服务 stub 创建失败，检查对应 channel 是否建立成功"));
    }
    return bAllCreated;
}

FNetworkResult UNetworkManager::MakePendingResult(const TCHAR* RpcName) const
{
    FNetworkResult Result;

    if (!IsConnected())
    {
        Result.ErrorCode = NetworkError::NotConnected;
        Result.ErrorMessage = FString::Printf(TEXT("%s：尚未连接服务端"), RpcName);
    }
    else
    {
        // 本轮只交付传输层，业务 RPC 未接入；明确报 Unimplemented，绝不返回假数据
        Result.ErrorCode = NetworkError::Unimplemented;
        Result.ErrorMessage = FString::Printf(TEXT("%s：客户端业务调用尚未接入"), RpcName);
    }

    UE_LOG(LogTemp, Warning, TEXT("[Network] %s 未发起调用（%s / %d）"),
        RpcName, NetworkError::ToString(Result.ErrorCode), Result.ErrorCode);

    return Result;
}

const TCHAR* NetworkError::ToString(int32 ErrorCode)
{
    switch (ErrorCode)
    {
    case Success:
        return TEXT("Success");
    case NotConnected:
        return TEXT("NotConnected");
    case ChannelNotReady:
        return TEXT("ChannelNotReady");
    case DeadlineExceeded:
        return TEXT("DeadlineExceeded");
    case InvalidEndpoint:
        return TEXT("InvalidEndpoint");
    case Unimplemented:
        return TEXT("Unimplemented");
    case GrpcFailure:
        return TEXT("GrpcFailure");
    case InvalidParameter:
        return TEXT("InvalidParameter");
    case CooldownActive:
        return TEXT("CooldownActive");
    case ServiceUnimplemented:
        return TEXT("ServiceUnimplemented");
    default:
        return TEXT("ServerErrorCode");
    }
}

// ---------------------------------------------------------------------------
// 业务接口骨架：签名与 error_code 回传通道已就绪，等接真实 RPC 时在这里填 stub 调用。
// 目前一律走 MakePendingResult，不返回任何伪造的成功数据。
// ---------------------------------------------------------------------------

void UNetworkManager::GetPlayerInfo(uint64 SteamID, TFunction<void(const FNetworkResult&, const FString&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("CharacterGrowthService.GetPlayerInfo")), FString());
    }
}

void UNetworkManager::LevelUp(uint64 SteamID, uint64 CurrentExp, uint64 AddExp, TFunction<void(const FNetworkResult&, int32)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("CharacterGrowthService.LevelUp")), 0);
    }
}

void UNetworkManager::AllocateAttribute(uint64 SteamID, const FString& AttributeType, uint32 Points, TFunction<void(const FNetworkResult&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("CharacterGrowthService.AllocateAttribute")));
    }
}

void UNetworkManager::GetPlayerSkills(uint64 SteamID, TFunction<void(const FNetworkResult&, const TArray<FSkillInfo>&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("SkillSystemService.GetPlayerSkills")), TArray<FSkillInfo>());
    }
}

void UNetworkManager::EquipSkill(uint64 SteamID, uint32 SkillID, uint32 SlotIndex, bool Equip, TFunction<void(const FNetworkResult&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("SkillSystemService.EquipSkill")));
    }
}

void UNetworkManager::UpdateProficiency(uint64 SteamID, uint32 SkillID, uint32 Exp, TFunction<void(const FNetworkResult&, uint32, uint32)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("SkillSystemService.UpdateProficiency")), 0, 0);
    }
}

void UNetworkManager::GetTowerProgress(uint64 SteamID, TFunction<void(const FNetworkResult&, int32, int32)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("TowerClimbService.GetTowerProgress")), 0, 0);
    }
}

void UNetworkManager::GenerateFloor(uint64 SteamID, int32 FloorNumber, const TArray<FString>& PlayerTags, TFunction<void(const FNetworkResult&, const FFloorInfo&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("TowerClimbService.GenerateFloor")), FFloorInfo());
    }
}

void UNetworkManager::CompleteFloor(uint64 SteamID, int32 FloorNumber, bool Victory, TFunction<void(const FNetworkResult&, int32, int32)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("TowerClimbService.CompleteFloor")), 0, 0);
    }
}

void UNetworkManager::GetListings(TFunction<void(const FNetworkResult&, const TArray<FListingInfo>&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("TradingService.GetListings(已由 CosmeticService 取代)")), TArray<FListingInfo>());
    }
}

void UNetworkManager::CreateListing(uint64 SellerID, uint32 ItemID, uint32 Price, TFunction<void(const FNetworkResult&, uint64)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("TradingService.CreateListing(已由 CosmeticService 取代)")), 0);
    }
}

void UNetworkManager::PurchaseItem(uint64 ListingID, uint64 BuyerID, uint32 Price, TFunction<void(const FNetworkResult&, uint32)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("TradingService.PurchaseItem(已由 CosmeticService 取代)")), 0);
    }
}

void UNetworkManager::ReportPlayerAction(uint64 SteamID, const FString& ActionType, uint32 Value, TFunction<void(const FNetworkResult&, bool)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("AntiCheatService.ReportPlayerAction")), false);
    }
}

// ---------------------------------------------------------------------------
// Item（8004）：真实 RPC + 生成的 pb 结构 → ItemTypes.h 客户端结构
// ---------------------------------------------------------------------------

namespace
{
    FString NewIdempotencyKey()
    {
        return FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    }

    FNetworkResult MakeRpcError(int32 ErrorCode, const TCHAR* RpcName, const FString& Detail)
    {
        FNetworkResult Result;
        Result.ErrorCode = ErrorCode;
        Result.ErrorMessage = Detail.IsEmpty()
            ? FString::Printf(TEXT("%s: %s"), RpcName, NetworkError::ToString(ErrorCode))
            : FString::Printf(TEXT("%s: %s (%s)"), RpcName, NetworkError::ToString(ErrorCode), *Detail);
        UE_LOG(LogTemp, Warning, TEXT("[Network] %s"), *Result.ErrorMessage);
        return Result;
    }

    // gRPC 状态 → error_code：传输层失败归 NetworkError 区间；调用成功则原样透传服务端 error_code
    FNetworkResult MapUnaryResult(const grpc::Status& Status, int32 ServerErrorCode, const TCHAR* RpcName)
    {
        if (!Status.ok())
        {
            int32 Code = NetworkError::GrpcFailure;
            switch (Status.error_code())
            {
            case grpc::StatusCode::DEADLINE_EXCEEDED:
                Code = NetworkError::DeadlineExceeded;
                break;
            case grpc::StatusCode::UNAVAILABLE:
                Code = NetworkError::ChannelNotReady;
                break;
            case grpc::StatusCode::UNIMPLEMENTED:
                // 服务端未实现（当前 8006 全部如此）：单独一码，调用方才能如实显示“未开放”
                Code = NetworkError::ServiceUnimplemented;
                break;
            default:
                break;
            }

            const FString Detail = FString::Printf(TEXT("gRPC %d %s"),
                static_cast<int32>(Status.error_code()), UTF8_TO_TCHAR(Status.error_message().c_str()));
            return MakeRpcError(Code, RpcName, Detail);
        }

        FNetworkResult Result;
        Result.ErrorCode = ServerErrorCode;
        if (ServerErrorCode != NetworkError::Success)
        {
            Result.ErrorMessage = FString::Printf(TEXT("%s: 服务端 error_code=%d"), RpcName, ServerErrorCode);
            UE_LOG(LogTemp, Warning, TEXT("[Network] %s"), *Result.ErrorMessage);
        }
        return Result;
    }

    // 后台线程执行一次 unary 调用（阻塞式 stub 不能在 game thread 上跑），结果回 game thread 再回调
    template <typename TPayload>
    void DispatchUnaryRpc(const std::shared_ptr<GRPCChannel>& Channel,
        TFunction<void(grpc::ClientContext&, FNetworkResult&, TPayload&)> Call,
        TFunction<void(const FNetworkResult&, const TPayload&)> OnDone)
    {
        Async(EAsyncExecution::ThreadPool, [Channel, Call, OnDone]()
        {
            FNetworkResult Result;
            TPayload Payload;
            grpc::ClientContext Context;
            Channel->PrepareRpcContext(Context);
            Call(Context, Result, Payload);

            AsyncTask(ENamedThreads::GameThread, [Result, Payload, OnDone]()
            {
                if (OnDone)
                {
                    OnDone(Result, Payload);
                }
            });
        });
    }

    struct FInventoryFilter
    {
        ItemService::ItemType Category = ItemService::ITEM_TYPE_UNSPECIFIED;
        ItemService::ItemContainer Container = ItemService::CONTAINER_UNSPECIFIED;
    };

    // 页签 → proto 过滤条件。材料页按容器过滤（心核/秘典/赛季材料共用独立材料页），
    // 塔之石是唯一装备、不占格不入仓库，因此不按容器过滤。
    FInventoryFilter MakeInventoryFilter(EInventoryTab Tab)
    {
        FInventoryFilter Filter;
        switch (Tab)
        {
        case EInventoryTab::TowerStone:
            Filter.Category = ItemService::ITEM_TYPE_EQUIPMENT;
            break;
        case EInventoryTab::Consumable:
            Filter.Category = ItemService::ITEM_TYPE_CONSUMABLE;
            Filter.Container = ItemService::CONTAINER_CONSUMABLE;
            break;
        case EInventoryTab::Material:
            Filter.Container = ItemService::CONTAINER_MATERIAL;
            break;
        }
        return Filter;
    }

    void WarnIfStackOverflow(uint32 ItemID, uint32 Count)
    {
        if (Count > MaxMaterialStackCount)
        {
            // 不做截断：截断等于伪造数据，只告警，真实值原样交给上层
            UE_LOG(LogTemp, Warning, TEXT("[Network] 道具 %u 的 count=%u 超过单实例上限 %u，原样保留"), ItemID, Count, MaxMaterialStackCount);
        }
    }

    void ConvertItemInstance(const ItemService::ItemInstance& In, FInventoryItem& Out)
    {
        Out.InstanceID = UTF8_TO_TCHAR(In.instance_id().c_str());
        Out.ItemID = In.item_id();
        Out.Count = In.count();
        Out.bBound = In.bound();
        Out.SlotIndex = In.slot_index();
        Out.Version = In.version();
        Out.AcquiredAt = static_cast<int64>(In.acquired_at());
        Out.Source = UTF8_TO_TCHAR(In.source().c_str());
        Out.RunID = UTF8_TO_TCHAR(In.run_id().c_str());
        Out.DropUID = UTF8_TO_TCHAR(In.drop_uid().c_str());
        WarnIfStackOverflow(Out.ItemID, Out.Count);
    }

    void ConvertItemStack(const ItemService::ItemStack& In, FInventoryStack& Out)
    {
        Out.InstanceID = UTF8_TO_TCHAR(In.instance_id().c_str());
        Out.ItemID = In.item_id();
        Out.ItemType = static_cast<int32>(In.item_type());
        Out.Count = In.count();
        Out.bBound = In.bound();
        Out.Container = static_cast<int32>(In.container());
        Out.SeasonID = UTF8_TO_TCHAR(In.season_id().c_str());
        Out.ExpiresAt = static_cast<int64>(In.expires_at());
        Out.AcquiredAt = static_cast<int64>(In.acquired_at());
        WarnIfStackOverflow(Out.ItemID, Out.Count);
    }

    void ConvertInventoryResponse(const ItemService::GetInventoryResponse& In, FInventoryPage& Out)
    {
        Out.Items.Reserve(In.items_size());
        for (int32 Index = 0; Index < In.items_size(); ++Index)
        {
            FInventoryItem Item;
            ConvertItemInstance(In.items(Index), Item);
            Out.Items.Add(MoveTemp(Item));
        }

        Out.Stacks.Reserve(In.stacks_size());
        for (int32 Index = 0; Index < In.stacks_size(); ++Index)
        {
            FInventoryStack Stack;
            ConvertItemStack(In.stacks(Index), Stack);
            Out.Stacks.Add(MoveTemp(Stack));
        }

        Out.UsedSlots = In.used_slots();
        Out.Capacity = In.capacity();
        Out.Total = In.total();
    }

    void ConvertMailSummary(const ItemService::MailSummary& In, FMailSummary& Out)
    {
        Out.MailID = UTF8_TO_TCHAR(In.mail_id().c_str());
        Out.Sender = UTF8_TO_TCHAR(In.sender().c_str());
        Out.Title = UTF8_TO_TCHAR(In.title().c_str());
        Out.MailType = In.mail_type();
        Out.CreatedAt = static_cast<int64>(In.created_at());
        Out.ExpiresAt = static_cast<int64>(In.expires_at());
        Out.bClaimed = In.claimed();
        Out.bRevoked = In.revoked();
        Out.AttachmentCount = In.attachment_count();
    }

    void ConvertTowerGateStatus(const ItemService::TowerGateStatus& In, FTowerGateStatus& Out)
    {
        Out.TowerID = UTF8_TO_TCHAR(In.tower_id().c_str());
        Out.GateID = In.gate_id();
        Out.RequiredFragments = In.required_fragments();
        Out.CurrentFragments = In.current_fragments();
        Out.bUnlocked = In.unlocked();
        Out.UnlockedAt = static_cast<int64>(In.unlocked_at());
    }
}

void UNetworkManager::GetInventory(uint64 SteamID, EInventoryTab Tab, uint32 Offset, uint32 Limit,
    TFunction<void(const FNetworkResult&, const FInventoryPage&)> Callback)
{
    static const TCHAR* RpcName = TEXT("ItemService.GetInventory");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Item)] : nullptr;
    std::shared_ptr<ItemService::ItemService::Stub> Stub = Rpc ? Rpc->ItemStub : nullptr;
    if (!Channel || !Stub)
    {
        // 未连接就不发起调用，也不返回任何伪造条目
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("ItemService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FInventoryPage());
        }
        return;
    }

    const FInventoryFilter Filter = MakeInventoryFilter(Tab);

    ItemService::GetInventoryRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_offset(Offset);
    Request.set_limit(Limit);
    Request.set_category(Filter.Category);
    Request.set_container(Filter.Container);

    DispatchUnaryRpc<FInventoryPage>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FInventoryPage& Page)
        {
            ItemService::GetInventoryResponse Response;
            const grpc::Status Status = Stub->GetInventory(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Result.IsOk())
            {
                ConvertInventoryResponse(Response, Page);
            }
        },
        Callback);
}

void UNetworkManager::GetMailbox(uint64 SteamID, uint32 Offset, uint32 Limit, bool bIncludeExpired,
    TFunction<void(const FNetworkResult&, const FMailboxPage&)> Callback)
{
    static const TCHAR* RpcName = TEXT("ItemService.GetMailbox");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Item)] : nullptr;
    std::shared_ptr<ItemService::ItemService::Stub> Stub = Rpc ? Rpc->ItemStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("ItemService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FMailboxPage());
        }
        return;
    }

    ItemService::GetMailboxRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_offset(Offset);
    Request.set_limit(Limit);
    Request.set_include_expired(bIncludeExpired);

    DispatchUnaryRpc<FMailboxPage>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FMailboxPage& Page)
        {
            ItemService::GetMailboxResponse Response;
            const grpc::Status Status = Stub->GetMailbox(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Result.IsOk())
            {
                Page.Mails.Reserve(Response.mails_size());
                for (int32 Index = 0; Index < Response.mails_size(); ++Index)
                {
                    FMailSummary Mail;
                    ConvertMailSummary(Response.mails(Index), Mail);
                    Page.Mails.Add(MoveTemp(Mail));
                }
                Page.Total = Response.total();
            }
        },
        Callback);
}

void UNetworkManager::ClaimMail(uint64 SteamID, const FString& MailID, const FString& IdempotencyKey,
    TFunction<void(const FNetworkResult&, const FMailClaimResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("ItemService.ClaimMail");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Item)] : nullptr;
    std::shared_ptr<ItemService::ItemService::Stub> Stub = Rpc ? Rpc->ItemStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("ItemService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FMailClaimResult());
        }
        return;
    }

    ItemService::ClaimMailRequest Request;
    Request.set_steam_id(SteamID);
    // 空 mail_id 表示一键领取全部可领邮件
    Request.set_mail_id(TCHAR_TO_UTF8(*MailID));
    Request.set_idempotency_key(TCHAR_TO_UTF8(*(IdempotencyKey.IsEmpty() ? NewIdempotencyKey() : IdempotencyKey)));

    DispatchUnaryRpc<FMailClaimResult>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FMailClaimResult& Claim)
        {
            ItemService::ClaimMailResponse Response;
            const grpc::Status Status = Stub->ClaimMail(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Result.IsOk())
            {
                Claim.GrantedInstanceIDs.Reserve(Response.granted_instance_ids_size());
                for (int32 Index = 0; Index < Response.granted_instance_ids_size(); ++Index)
                {
                    Claim.GrantedInstanceIDs.Add(UTF8_TO_TCHAR(Response.granted_instance_ids(Index).c_str()));
                }
                Claim.TotalItemCount = Response.total_item_count();
                Claim.bReplayed = Response.replayed();
            }
        },
        Callback);
}

void UNetworkManager::GetTowerGateStatus(uint64 SteamID, const FString& TowerID,
    TFunction<void(const FNetworkResult&, const TArray<FTowerGateStatus>&)> Callback)
{
    static const TCHAR* RpcName = TEXT("ItemService.GetTowerGateStatus");

    if (TowerID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidEndpoint, RpcName, TEXT("TowerID 为空"));
        if (Callback)
        {
            Callback(Result, TArray<FTowerGateStatus>());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Item)] : nullptr;
    std::shared_ptr<ItemService::ItemService::Stub> Stub = Rpc ? Rpc->ItemStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("ItemService 通道未建立"));
        if (Callback)
        {
            Callback(Result, TArray<FTowerGateStatus>());
        }
        return;
    }

    ItemService::GetTowerGateStatusRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_tower_id(TCHAR_TO_UTF8(*TowerID));

    DispatchUnaryRpc<TArray<FTowerGateStatus>>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, TArray<FTowerGateStatus>& Gates)
        {
            ItemService::GetTowerGateStatusResponse Response;
            const grpc::Status Status = Stub->GetTowerGateStatus(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Result.IsOk())
            {
                Gates.Reserve(Response.gates_size());
                for (int32 Index = 0; Index < Response.gates_size(); ++Index)
                {
                    FTowerGateStatus Gate;
                    ConvertTowerGateStatus(Response.gates(Index), Gate);
                    Gates.Add(MoveTemp(Gate));
                }
            }
        },
        Callback);
}

void UNetworkManager::UnlockTowerGate(uint64 SteamID, const FString& TowerID, uint32 GateID, uint32 CollectedFragments,
    const FString& IdempotencyKey, TFunction<void(const FNetworkResult&, const FTowerGateStatus&, bool)> Callback)
{
    static const TCHAR* RpcName = TEXT("ItemService.UnlockTowerGate");

    if (TowerID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidEndpoint, RpcName, TEXT("TowerID 为空"));
        if (Callback)
        {
            Callback(Result, FTowerGateStatus(), false);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Item)] : nullptr;
    std::shared_ptr<ItemService::ItemService::Stub> Stub = Rpc ? Rpc->ItemStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("ItemService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FTowerGateStatus(), false);
        }
        return;
    }

    ItemService::UnlockTowerGateRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_tower_id(TCHAR_TO_UTF8(*TowerID));
    Request.set_gate_id(GateID);
    Request.set_collected_fragments(CollectedFragments);
    Request.set_idempotency_key(TCHAR_TO_UTF8(*(IdempotencyKey.IsEmpty() ? NewIdempotencyKey() : IdempotencyKey)));

    // 回包是两个值（gate + replayed），包成小结构体走通用分发
    struct FUnlockPayload
    {
        FTowerGateStatus Gate;
        bool bReplayed = false;
    };

    DispatchUnaryRpc<FUnlockPayload>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FUnlockPayload& Payload)
        {
            ItemService::UnlockTowerGateResponse Response;
            const grpc::Status Status = Stub->UnlockTowerGate(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                // 业务失败（如 GATE_ALREADY_UNLOCKED）时服务端仍会带回当前塔门状态，一并映射
                if (Response.has_gate())
                {
                    ConvertTowerGateStatus(Response.gate(), Payload.Gate);
                }
                Payload.bReplayed = Response.replayed();
            }
        },
        [Callback](const FNetworkResult& Result, const FUnlockPayload& Payload)
        {
            if (Callback)
            {
                Callback(Result, Payload.Gate, Payload.bReplayed);
            }
        });
}

// ---------------------------------------------------------------------------
// Matchmaking / 黑名单（8003）：真实 RPC + pb → MatchTypes.h 客户端结构
// ---------------------------------------------------------------------------

namespace
{
    void ConvertMatchTicket(const TowerClimbService::MatchTicket& In, FMatchTicket& Out)
    {
        Out.TicketID = UTF8_TO_TCHAR(In.ticket_id().c_str());
        Out.SteamID = In.steam_id();
        Out.TowerFloor = In.tower_floor();
        Out.PartySize = In.party_size();
        Out.PowerScore = In.power_score();
        Out.SelectedTags.Reserve(In.selected_tags_size());
        for (int32 Index = 0; Index < In.selected_tags_size(); ++Index)
        {
            Out.SelectedTags.Add(In.selected_tags(Index));
        }
        Out.CreatedAt = static_cast<int64>(In.created_at());
        Out.ExpiresAt = static_cast<int64>(In.expires_at());
        Out.Status = static_cast<EMatchTicketStatus>(In.status());
        Out.TowerID = UTF8_TO_TCHAR(In.tower_id().c_str());
        Out.StartFloor = In.start_floor();
        Out.Mode = static_cast<EMatchMode>(In.mode());
        Out.PartyID = UTF8_TO_TCHAR(In.party_id().c_str());
    }

    void ConvertMatchFound(const TowerClimbService::MatchFound& In, FMatchFound& Out)
    {
        Out.MatchID = UTF8_TO_TCHAR(In.match_id().c_str());
        Out.TicketID = UTF8_TO_TCHAR(In.ticket_id().c_str());
        Out.TowerFloor = In.tower_floor();
        Out.SteamIDs.Reserve(In.steam_ids_size());
        for (int32 Index = 0; Index < In.steam_ids_size(); ++Index)
        {
            Out.SteamIDs.Add(In.steam_ids(Index));
        }
        Out.AssignedRegion = UTF8_TO_TCHAR(In.assigned_region().c_str());
        Out.ConfirmDeadline = static_cast<int64>(In.confirm_deadline());
        Out.ResultSig = UTF8_TO_TCHAR(In.result_sig().c_str());
    }

    void ConvertRestriction(const TowerClimbService::MatchmakingRestriction& In, FMatchmakingRestriction& Out)
    {
        Out.SteamID = In.steam_id();
        Out.RestrictionID = UTF8_TO_TCHAR(In.restriction_id().c_str());
        Out.ReasonCode = In.reason_code();
        Out.StartAt = static_cast<int64>(In.start_at());
        Out.EndAt = static_cast<int64>(In.end_at());
        Out.bMatchmakingBanned = In.matchmaking_banned();
    }

    void ConvertBlockEntry(const TowerClimbService::BlockEntry& In, FBlockEntry& Out)
    {
        Out.OwnerSteamID = In.owner_steam_id();
        Out.BlockedSteamID = In.blocked_steam_id();
        Out.Reason = UTF8_TO_TCHAR(In.reason().c_str());
        Out.CreatedAt = static_cast<int64>(In.created_at());
    }
}

void UNetworkManager::CreateMatchTicket(uint64 SteamID, const FMatchTicketRequest& Request,
    TFunction<void(const FNetworkResult&, const FMatchTicketResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("MatchmakingService.CreateMatchTicket");

    // ---- 客户端前置校验：非法或未到时间的请求不发出 ----
    if (Request.PartySize < static_cast<uint32>(MatchMinPartySize) || Request.PartySize > static_cast<uint32>(MatchMaxPartySize))
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName,
            FString::Printf(TEXT("party_size 必须在 %d–%d，当前 %u"), MatchMinPartySize, MatchMaxPartySize, Request.PartySize));
        if (Callback)
        {
            Callback(Result, FMatchTicketResult());
        }
        return;
    }

    if (Request.Mode == EMatchMode::SeasonInfinite && Request.PartyID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("无限塔匹配必须带 party_id"));
        if (Callback)
        {
            Callback(Result, FMatchTicketResult());
        }
        return;
    }

    const double Now = FPlatformTime::Seconds();
    if (LastMatchCancelSeconds > 0.0)
    {
        const double Remaining = MatchCancelCooldownSeconds - (Now - LastMatchCancelSeconds);
        if (Remaining > 0.0)
        {
            const FNetworkResult Result = MakeRpcError(NetworkError::CooldownActive, RpcName,
                FString::Printf(TEXT("取消后冷却中，还需 %.0f 秒"), Remaining));
            if (Callback)
            {
                Callback(Result, FMatchTicketResult());
            }
            return;
        }
    }

    if (LastMatchCreateSeconds > 0.0)
    {
        const double Remaining = MatchRetryIntervalSeconds - (Now - LastMatchCreateSeconds);
        if (Remaining > 0.0)
        {
            const FNetworkResult Result = MakeRpcError(NetworkError::CooldownActive, RpcName,
                FString::Printf(TEXT("重试间隔未到，还需 %.0f 秒"), Remaining));
            if (Callback)
            {
                Callback(Result, FMatchTicketResult());
            }
            return;
        }
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)] : nullptr;
    std::shared_ptr<TowerClimbService::MatchmakingService::Stub> Stub = Rpc ? Rpc->MatchmakingStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("MatchmakingService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FMatchTicketResult());
        }
        return;
    }

    TowerClimbService::CreateMatchTicketRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_tower_floor(Request.TowerFloor);
    GrpcRequest.set_party_size(Request.PartySize);
    GrpcRequest.set_power_score(Request.PowerScore);
    for (int32 Index = 0; Index < Request.SelectedTags.Num(); ++Index)
    {
        GrpcRequest.add_selected_tags(Request.SelectedTags[Index]);
    }
    GrpcRequest.set_tower_id(TCHAR_TO_UTF8(*Request.TowerID));
    GrpcRequest.set_start_floor(Request.StartFloor);
    GrpcRequest.set_mode(static_cast<uint32>(Request.Mode));
    GrpcRequest.set_party_id(TCHAR_TO_UTF8(*Request.PartyID));

    // 发起即计时，用于限制重试频率；服务端 MATCH_RETRY_TOO_SOON 仍原样透传
    LastMatchCreateSeconds = Now;

    DispatchUnaryRpc<FMatchTicketResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FMatchTicketResult& Out)
        {
            TowerClimbService::CreateMatchTicketResponse Response;
            const grpc::Status Status = Stub->CreateMatchTicket(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                if (Response.has_ticket())
                {
                    ConvertMatchTicket(Response.ticket(), Out.Ticket);
                    Out.bHasTicket = true;
                }
                if (Response.has_restriction())
                {
                    ConvertRestriction(Response.restriction(), Out.Restriction);
                    Out.bHasRestriction = true;
                }
            }
        },
        Callback);
}

void UNetworkManager::CancelMatchTicket(uint64 SteamID, const FString& TicketID,
    TFunction<void(const FNetworkResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("MatchmakingService.CancelMatchTicket");

    if (TicketID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("ticket_id 为空"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)] : nullptr;
    std::shared_ptr<TowerClimbService::MatchmakingService::Stub> Stub = Rpc ? Rpc->MatchmakingStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("MatchmakingService 通道未建立"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    TowerClimbService::CancelMatchTicketRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_ticket_id(TCHAR_TO_UTF8(*TicketID));

    // 取消后 30 s 冷却从这里开始计时（保守：请求发出即计，避免反复进退队列）
    LastMatchCancelSeconds = FPlatformTime::Seconds();

    DispatchUnaryRpc<bool>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, bool&)
        {
            TowerClimbService::CancelMatchTicketResponse Response;
            const grpc::Status Status = Stub->CancelMatchTicket(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
        },
        [Callback](const FNetworkResult& Result, const bool&)
        {
            if (Callback)
            {
                Callback(Result);
            }
        });
}

void UNetworkManager::GetMatchStatus(uint64 SteamID, const FString& TicketID,
    TFunction<void(const FNetworkResult&, const FMatchStatusResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("MatchmakingService.GetMatchStatus");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)] : nullptr;
    std::shared_ptr<TowerClimbService::MatchmakingService::Stub> Stub = Rpc ? Rpc->MatchmakingStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("MatchmakingService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FMatchStatusResult());
        }
        return;
    }

    TowerClimbService::GetMatchStatusRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_ticket_id(TCHAR_TO_UTF8(*TicketID));

    DispatchUnaryRpc<FMatchStatusResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FMatchStatusResult& Out)
        {
            TowerClimbService::GetMatchStatusResponse Response;
            const grpc::Status Status = Stub->GetMatchStatus(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                if (Response.has_ticket())
                {
                    ConvertMatchTicket(Response.ticket(), Out.Ticket);
                    Out.bHasTicket = true;
                }
                if (Response.has_match())
                {
                    ConvertMatchFound(Response.match(), Out.Match);
                    Out.bHasMatch = true;
                }
            }
        },
        Callback);
}

void UNetworkManager::RespondMatchFound(uint64 SteamID, const FString& MatchID, bool bAccepted,
    TFunction<void(const FNetworkResult&, const FMatchAcceptResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("MatchmakingService.RespondMatchFound");

    if (MatchID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("match_id 为空"));
        if (Callback)
        {
            Callback(Result, FMatchAcceptResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)] : nullptr;
    std::shared_ptr<TowerClimbService::MatchmakingService::Stub> Stub = Rpc ? Rpc->MatchmakingStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("MatchmakingService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FMatchAcceptResult());
        }
        return;
    }

    TowerClimbService::RespondMatchFoundRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_match_id(TCHAR_TO_UTF8(*MatchID));
    GrpcRequest.set_accepted(bAccepted);

    DispatchUnaryRpc<FMatchAcceptResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FMatchAcceptResult& Out)
        {
            TowerClimbService::RespondMatchFoundResponse Response;
            const grpc::Status Status = Stub->RespondMatchFound(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                // accepted=false 时服务端不返回 run_id，这里保持为空，不编造
                Out.RunID = UTF8_TO_TCHAR(Response.run_id().c_str());
            }
        },
        Callback);
}

void UNetworkManager::BlockPlayer(uint64 SteamID, uint64 TargetSteamID, const FString& Reason,
    TFunction<void(const FNetworkResult&, const FBlockEntry&)> Callback)
{
    static const TCHAR* RpcName = TEXT("TowerClimbService.BlockPlayer");

    if (TargetSteamID == 0 || TargetSteamID == SteamID)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("target_steam_id 非法"));
        if (Callback)
        {
            Callback(Result, FBlockEntry());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)] : nullptr;
    std::shared_ptr<TowerClimbService::TowerClimbService::Stub> Stub = Rpc ? Rpc->TowerClimbStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("TowerClimbService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FBlockEntry());
        }
        return;
    }

    TowerClimbService::BlockPlayerRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_target_steam_id(TargetSteamID);
    GrpcRequest.set_reason(TCHAR_TO_UTF8(*Reason));

    DispatchUnaryRpc<FBlockEntry>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FBlockEntry& Out)
        {
            TowerClimbService::BlockPlayerResponse Response;
            const grpc::Status Status = Stub->BlockPlayer(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok() && Response.has_entry())
            {
                ConvertBlockEntry(Response.entry(), Out);
            }
        },
        Callback);
}

void UNetworkManager::UnblockPlayer(uint64 SteamID, uint64 TargetSteamID,
    TFunction<void(const FNetworkResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("TowerClimbService.UnblockPlayer");

    if (TargetSteamID == 0)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("target_steam_id 为 0"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)] : nullptr;
    std::shared_ptr<TowerClimbService::TowerClimbService::Stub> Stub = Rpc ? Rpc->TowerClimbStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("TowerClimbService 通道未建立"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    TowerClimbService::UnblockPlayerRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_target_steam_id(TargetSteamID);

    DispatchUnaryRpc<bool>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, bool&)
        {
            TowerClimbService::UnblockPlayerResponse Response;
            const grpc::Status Status = Stub->UnblockPlayer(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
        },
        [Callback](const FNetworkResult& Result, const bool&)
        {
            if (Callback)
            {
                Callback(Result);
            }
        });
}

void UNetworkManager::GetBlocklist(uint64 SteamID, TFunction<void(const FNetworkResult&, const TArray<FBlockEntry>&)> Callback)
{
    static const TCHAR* RpcName = TEXT("TowerClimbService.GetBlocklist");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::TowerClimb)] : nullptr;
    std::shared_ptr<TowerClimbService::TowerClimbService::Stub> Stub = Rpc ? Rpc->TowerClimbStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("TowerClimbService 通道未建立"));
        if (Callback)
        {
            Callback(Result, TArray<FBlockEntry>());
        }
        return;
    }

    TowerClimbService::GetBlocklistRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);

    DispatchUnaryRpc<TArray<FBlockEntry>>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, TArray<FBlockEntry>& Entries)
        {
            TowerClimbService::GetBlocklistResponse Response;
            const grpc::Status Status = Stub->GetBlocklist(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Entries.Reserve(Response.entries_size());
                for (int32 Index = 0; Index < Response.entries_size(); ++Index)
                {
                    FBlockEntry Entry;
                    ConvertBlockEntry(Response.entries(Index), Entry);
                    Entries.Add(MoveTemp(Entry));
                }
            }
        },
        Callback);
}

// ---------------------------------------------------------------------------
// 8001 突破 / 8002 变体解锁 / 8007 Steam / 8008 举报申诉 / 8004 UseItem
// ---------------------------------------------------------------------------

namespace
{
    void ConvertEvidenceToProto(const FReportEvidence& In, AntiCheatService::ReportEvidenceRef* Out)
    {
        Out->set_evidence_id(TCHAR_TO_UTF8(*In.EvidenceID));
        Out->set_evidence_type(static_cast<uint32>(In.EvidenceType));
        Out->set_storage_uri(TCHAR_TO_UTF8(*In.StorageURI));
        Out->set_sha256(TCHAR_TO_UTF8(*In.SHA256));
        Out->set_captured_at(static_cast<uint64>(In.CapturedAt));
    }

    void ConvertEvidenceFromProto(const AntiCheatService::ReportEvidenceRef& In, FReportEvidence& Out)
    {
        Out.EvidenceID = UTF8_TO_TCHAR(In.evidence_id().c_str());
        Out.EvidenceType = static_cast<EReportEvidenceType>(In.evidence_type());
        Out.StorageURI = UTF8_TO_TCHAR(In.storage_uri().c_str());
        Out.SHA256 = UTF8_TO_TCHAR(In.sha256().c_str());
        Out.CapturedAt = static_cast<int64>(In.captured_at());
    }

    void ConvertReportTicket(const AntiCheatService::ReportTicket& In, FReportTicket& Out)
    {
        Out.TicketID = UTF8_TO_TCHAR(In.ticket_id().c_str());
        Out.ReporterID = In.reporter_id();
        Out.SuspectID = In.suspect_id();
        Out.ViolationType = static_cast<EViolationType>(In.violation_type());
        Out.Reason = UTF8_TO_TCHAR(In.reason().c_str());
        Out.RunID = UTF8_TO_TCHAR(In.run_id().c_str());
        Out.Status = static_cast<EReportTicketStatus>(In.status());
        Out.Evidence.Reserve(In.evidence_size());
        for (int32 Index = 0; Index < In.evidence_size(); ++Index)
        {
            FReportEvidence Evidence;
            ConvertEvidenceFromProto(In.evidence(Index), Evidence);
            Out.Evidence.Add(MoveTemp(Evidence));
        }
        Out.CreatedAt = static_cast<int64>(In.created_at());
        Out.UpdatedAt = static_cast<int64>(In.updated_at());
    }

    // 违规类型只有 1–4 四类（ReportTypes.h 的 VIOLATION_*）
    bool IsValidViolationType(EViolationType Type)
    {
        const int32 Value = static_cast<int32>(Type);
        return Value >= 1 && Value <= 4;
    }

    // 证据只收 DS 事件流(1)/战斗日志(2)；玩家录像(3) 服务端明确拒收，客户端也不发
    FString ValidateEvidence(const TArray<FReportEvidence>& Evidence)
    {
        for (int32 Index = 0; Index < Evidence.Num(); ++Index)
        {
            const int32 EvidenceType = static_cast<int32>(Evidence[Index].EvidenceType);
            if (EvidenceType != static_cast<int32>(EReportEvidenceType::DSEventStream)
                && EvidenceType != static_cast<int32>(EReportEvidenceType::BattleLog))
            {
                return FString::Printf(TEXT("证据类型 %d 不在受理范围（只收 DS 事件流 1 / 战斗日志 2）"), EvidenceType);
            }
            if (Evidence[Index].EvidenceID.IsEmpty())
            {
                return TEXT("证据缺少 evidence_id");
            }
        }
        return FString();
    }
}

void UNetworkManager::Breakthrough(uint64 SteamID, uint32 CurrentLevel, uint32 TargetLevel,
    const TArray<uint32>& MaterialItemIDs,
    TFunction<void(const FNetworkResult&, const FBreakthroughResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CharacterGrowthService.Breakthrough");

    // ---- 前置校验：只在突破点上、且角色确实已升到当前上限时才发请求 ----
    const int32 NodeIndex = BreakthroughRule::FindNodeIndex(CurrentLevel);
    if (NodeIndex == INDEX_NONE)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName,
            FString::Printf(TEXT("突破点必须是 60/70/80/90/100/110 之一（角色需先升到当前上限），当前 %u"), CurrentLevel));
        if (Callback)
        {
            Callback(Result, FBreakthroughResult());
        }
        return;
    }

    const uint32 ExpectedTarget = CurrentLevel + BreakthroughRule::LevelStep;
    if (TargetLevel != ExpectedTarget)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName,
            FString::Printf(TEXT("目标等级必须是 %u（每次突破 +%u），当前请求 %u"),
                ExpectedTarget, BreakthroughRule::LevelStep, TargetLevel));
        if (Callback)
        {
            Callback(Result, FBreakthroughResult());
        }
        return;
    }

    const uint32 RequiredCores = BreakthroughRule::NodeCoreCosts[NodeIndex];
    if (MaterialItemIDs.Num() != static_cast<int32>(RequiredCores))
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName,
            FString::Printf(TEXT("%u 级突破需要 %u 个塔之心核，当前提交 %d 个"),
                CurrentLevel, RequiredCores, MaterialItemIDs.Num()));
        if (Callback)
        {
            Callback(Result, FBreakthroughResult());
        }
        return;
    }

    for (int32 Index = 0; Index < MaterialItemIDs.Num(); ++Index)
    {
        if (MaterialItemIDs[Index] != BreakthroughRule::HeartCoreItemID)
        {
            const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName,
                FString::Printf(TEXT("突破材料只能是塔之心核 %u，收到 %u"),
                    BreakthroughRule::HeartCoreItemID, MaterialItemIDs[Index]));
            if (Callback)
            {
                Callback(Result, FBreakthroughResult());
            }
            return;
        }
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::CharacterGrowth)] : nullptr;
    std::shared_ptr<CharacterGrowthService::CharacterGrowthService::Stub> Stub = Rpc ? Rpc->CharacterGrowthStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CharacterGrowthService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FBreakthroughResult());
        }
        return;
    }

    CharacterGrowthService::BreakthroughRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_current_level(CurrentLevel);
    GrpcRequest.set_target_level(TargetLevel);
    for (int32 Index = 0; Index < MaterialItemIDs.Num(); ++Index)
    {
        GrpcRequest.add_material_item_ids(MaterialItemIDs[Index]);
    }
    // 幂等键由服务端按 (steam_id, breakthrough_point) 校验，客户端每次生成新键
    GrpcRequest.set_idempotency_key(TCHAR_TO_UTF8(*NewIdempotencyKey()));

    DispatchUnaryRpc<FBreakthroughResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FBreakthroughResult& Out)
        {
            CharacterGrowthService::BreakthroughResponse Response;
            const grpc::Status Status = Stub->Breakthrough(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.NewLevel = Response.new_level();
                Out.BreakthroughCount = Response.breakthrough_count();
                Out.bReplayed = Response.replayed();
            }
        },
        Callback);
}

void UNetworkManager::UnlockVariant(uint64 SteamID, const FVariantUnlockRequest& Request,
    TFunction<void(const FNetworkResult&, const FVariantUnlockResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SkillSystemService.UnlockVariant");

    if (Request.SkillID == 0 || Request.VariantID == 0)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName,
            FString::Printf(TEXT("skill_id/variant_id 不能为 0（当前 %u/%u）"), Request.SkillID, Request.VariantID));
        if (Callback)
        {
            Callback(Result, FVariantUnlockResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::SkillSystem)] : nullptr;
    std::shared_ptr<SkillSystemService::SkillSystemService::Stub> Stub = Rpc ? Rpc->SkillSystemStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SkillSystemService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FVariantUnlockResult());
        }
        return;
    }

    SkillSystemService::UnlockVariantRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_skill_id(Request.SkillID);
    GrpcRequest.set_variant_id(Request.VariantID);
    GrpcRequest.set_idempotency_key(TCHAR_TO_UTF8(*NewIdempotencyKey()));

    DispatchUnaryRpc<FVariantUnlockResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FVariantUnlockResult& Out)
        {
            SkillSystemService::UnlockVariantResponse Response;
            const grpc::Status Status = Stub->UnlockVariant(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.bUnlocked = Response.unlocked();
                Out.UnlockedVariantCount = Response.unlocked_variant_count();
            }
        },
        Callback);
}

void UNetworkManager::ValidateSession(uint64 SteamID, const FString& SessionToken,
    TFunction<void(const FNetworkResult&, const FSteamSessionResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SteamService.ValidateSession");

    if (SessionToken.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("session_token 为空"));
        if (Callback)
        {
            Callback(Result, FSteamSessionResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Steam)] : nullptr;
    std::shared_ptr<SteamService::SteamService::Stub> Stub = Rpc ? Rpc->SteamStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SteamService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FSteamSessionResult());
        }
        return;
    }

    SteamService::ValidateSessionRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_session_token(TCHAR_TO_UTF8(*SessionToken));

    DispatchUnaryRpc<FSteamSessionResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FSteamSessionResult& Out)
        {
            SteamService::ValidateSessionResponse Response;
            const grpc::Status Status = Stub->ValidateSession(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.bValid = Response.valid();
            }
        },
        Callback);
}

void UNetworkManager::UnlockAchievement(uint64 SteamID, const FString& AchievementID,
    TFunction<void(const FNetworkResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SteamService.UnlockAchievement");

    if (AchievementID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("achievement_id 为空"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Steam)] : nullptr;
    std::shared_ptr<SteamService::SteamService::Stub> Stub = Rpc ? Rpc->SteamStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SteamService 通道未建立"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    SteamService::UnlockAchievementRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_achievement_id(TCHAR_TO_UTF8(*AchievementID));

    DispatchUnaryRpc<bool>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, bool&)
        {
            SteamService::UnlockAchievementResponse Response;
            const grpc::Status Status = Stub->UnlockAchievement(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
        },
        [Callback](const FNetworkResult& Result, const bool&)
        {
            if (Callback)
            {
                Callback(Result);
            }
        });
}

void UNetworkManager::UpdateLeaderboard(uint64 SteamID, const FString& LeaderboardName, int32 Score,
    TFunction<void(const FNetworkResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SteamService.UpdateLeaderboard");

    if (LeaderboardName.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("leaderboard_name 为空"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Steam)] : nullptr;
    std::shared_ptr<SteamService::SteamService::Stub> Stub = Rpc ? Rpc->SteamStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SteamService 通道未建立"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    SteamService::UpdateLeaderboardRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_leaderboard_name(TCHAR_TO_UTF8(*LeaderboardName));
    GrpcRequest.set_score(Score);

    DispatchUnaryRpc<bool>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, bool&)
        {
            SteamService::UpdateLeaderboardResponse Response;
            const grpc::Status Status = Stub->UpdateLeaderboard(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
        },
        [Callback](const FNetworkResult& Result, const bool&)
        {
            if (Callback)
            {
                Callback(Result);
            }
        });
}

void UNetworkManager::SyncCloudSave(uint64 SteamID, const FString& SaveData,
    TFunction<void(const FNetworkResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SteamService.SyncCloudSave");

    if (SaveData.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("save_data 为空"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Steam)] : nullptr;
    std::shared_ptr<SteamService::SteamService::Stub> Stub = Rpc ? Rpc->SteamStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SteamService 通道未建立"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    SteamService::SyncCloudSaveRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_save_data(TCHAR_TO_UTF8(*SaveData));

    DispatchUnaryRpc<bool>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, bool&)
        {
            SteamService::SyncCloudSaveResponse Response;
            const grpc::Status Status = Stub->SyncCloudSave(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
        },
        [Callback](const FNetworkResult& Result, const bool&)
        {
            if (Callback)
            {
                Callback(Result);
            }
        });
}

void UNetworkManager::SubmitReport(const FReportSubmitRequest& Request,
    TFunction<void(const FNetworkResult&, const FReportSubmitResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("AntiCheatService.SubmitReport");

    if (Request.ReporterID == 0 || Request.SuspectID == 0)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("举报人与被举报人都不能为 0"));
        if (Callback)
        {
            Callback(Result, FReportSubmitResult());
        }
        return;
    }

    if (Request.ReporterID == Request.SuspectID)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("不能举报自己"));
        if (Callback)
        {
            Callback(Result, FReportSubmitResult());
        }
        return;
    }

    if (!IsValidViolationType(Request.ViolationType))
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName,
            FString::Printf(TEXT("违规类型必须是 1–4，当前 %d"), static_cast<int32>(Request.ViolationType)));
        if (Callback)
        {
            Callback(Result, FReportSubmitResult());
        }
        return;
    }

    if (Request.Reason.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("举报原因不能为空"));
        if (Callback)
        {
            Callback(Result, FReportSubmitResult());
        }
        return;
    }

    const FString EvidenceError = ValidateEvidence(Request.Evidence);
    if (!EvidenceError.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, EvidenceError);
        if (Callback)
        {
            Callback(Result, FReportSubmitResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::AntiCheat)] : nullptr;
    std::shared_ptr<AntiCheatService::AntiCheatService::Stub> Stub = Rpc ? Rpc->AntiCheatStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("AntiCheatService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FReportSubmitResult());
        }
        return;
    }

    AntiCheatService::SubmitReportRequest GrpcRequest;
    GrpcRequest.set_reporter_id(Request.ReporterID);
    GrpcRequest.set_suspect_id(Request.SuspectID);
    GrpcRequest.set_violation_type(static_cast<uint32>(Request.ViolationType));
    GrpcRequest.set_reason(TCHAR_TO_UTF8(*Request.Reason));
    GrpcRequest.set_run_id(TCHAR_TO_UTF8(*Request.RunID));
    for (int32 Index = 0; Index < Request.Evidence.Num(); ++Index)
    {
        ConvertEvidenceToProto(Request.Evidence[Index], GrpcRequest.add_evidence());
    }
    // 服务端按 (reporter, run, suspect) 做同局去重，幂等键每次新生成
    GrpcRequest.set_idempotency_key(TCHAR_TO_UTF8(*NewIdempotencyKey()));

    DispatchUnaryRpc<FReportSubmitResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FReportSubmitResult& Out)
        {
            AntiCheatService::SubmitReportResponse Response;
            const grpc::Status Status = Stub->SubmitReport(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok() && Response.has_ticket())
            {
                ConvertReportTicket(Response.ticket(), Out.Ticket);
                Out.bHasTicket = true;
            }
        },
        Callback);
}

void UNetworkManager::GetReportStatus(uint64 ReporterID, const FString& TicketID,
    TFunction<void(const FNetworkResult&, const FReportTicket&, bool)> Callback)
{
    static const TCHAR* RpcName = TEXT("AntiCheatService.GetReportStatus");

    if (TicketID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("ticket_id 为空"));
        if (Callback)
        {
            Callback(Result, FReportTicket(), false);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::AntiCheat)] : nullptr;
    std::shared_ptr<AntiCheatService::AntiCheatService::Stub> Stub = Rpc ? Rpc->AntiCheatStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("AntiCheatService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FReportTicket(), false);
        }
        return;
    }

    AntiCheatService::GetReportStatusRequest GrpcRequest;
    GrpcRequest.set_reporter_id(ReporterID);
    GrpcRequest.set_ticket_id(TCHAR_TO_UTF8(*TicketID));

    DispatchUnaryRpc<FReportSubmitResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FReportSubmitResult& Out)
        {
            AntiCheatService::GetReportStatusResponse Response;
            const grpc::Status Status = Stub->GetReportStatus(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok() && Response.has_ticket())
            {
                ConvertReportTicket(Response.ticket(), Out.Ticket);
                Out.bHasTicket = true;
            }
        },
        [Callback](const FNetworkResult& Result, const FReportSubmitResult& Out)
        {
            if (Callback)
            {
                Callback(Result, Out.Ticket, Out.bHasTicket);
            }
        });
}

void UNetworkManager::SubmitAppeal(const FAppealRequest& Request,
    TFunction<void(const FNetworkResult&, const FAppealResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("AntiCheatService.SubmitAppeal");

    if (Request.SteamID == 0 || Request.TicketID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("steam_id 或 ticket_id 为空"));
        if (Callback)
        {
            Callback(Result, FAppealResult());
        }
        return;
    }

    if (Request.Reason.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("申诉原因不能为空"));
        if (Callback)
        {
            Callback(Result, FAppealResult());
        }
        return;
    }

    const FString EvidenceError = ValidateEvidence(Request.Evidence);
    if (!EvidenceError.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, EvidenceError);
        if (Callback)
        {
            Callback(Result, FAppealResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::AntiCheat)] : nullptr;
    std::shared_ptr<AntiCheatService::AntiCheatService::Stub> Stub = Rpc ? Rpc->AntiCheatStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("AntiCheatService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FAppealResult());
        }
        return;
    }

    AntiCheatService::SubmitAppealRequest GrpcRequest;
    GrpcRequest.set_steam_id(Request.SteamID);
    GrpcRequest.set_ticket_id(TCHAR_TO_UTF8(*Request.TicketID));
    GrpcRequest.set_reason(TCHAR_TO_UTF8(*Request.Reason));
    for (int32 Index = 0; Index < Request.Evidence.Num(); ++Index)
    {
        ConvertEvidenceToProto(Request.Evidence[Index], GrpcRequest.add_evidence());
    }
    GrpcRequest.set_idempotency_key(TCHAR_TO_UTF8(*NewIdempotencyKey()));

    DispatchUnaryRpc<FAppealResult>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, FAppealResult& Out)
        {
            AntiCheatService::SubmitAppealResponse Response;
            const grpc::Status Status = Stub->SubmitAppeal(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.AppealID = UTF8_TO_TCHAR(Response.appeal_id().c_str());
            }
        },
        Callback);
}

void UNetworkManager::UseItem(uint64 SteamID, const FString& InstanceID, uint32 Count,
    TFunction<void(const FNetworkResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("ItemService.UseItem");

    if (InstanceID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("instance_id 为空"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    if (Count == 0)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("使用数量必须 ≥ 1"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Item)] : nullptr;
    std::shared_ptr<ItemService::ItemService::Stub> Stub = Rpc ? Rpc->ItemStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("ItemService 通道未建立"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    ItemService::UseItemRequest GrpcRequest;
    GrpcRequest.set_steam_id(SteamID);
    GrpcRequest.set_instance_id(TCHAR_TO_UTF8(*InstanceID));
    GrpcRequest.set_count(Count);
    GrpcRequest.set_idempotency_key(TCHAR_TO_UTF8(*NewIdempotencyKey()));

    // 服务端本阶段对 UseItem 返回 UNIMPLEMENTED，客户端不封装、不伪造成功
    DispatchUnaryRpc<bool>(Channel,
        [Stub, GrpcRequest](grpc::ClientContext& Context, FNetworkResult& Result, bool&)
        {
            ItemService::UseItemResponse Response;
            const grpc::Status Status = Stub->UseItem(&Context, GrpcRequest, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
        },
        [Callback](const FNetworkResult& Result, const bool&)
        {
            if (Callback)
            {
                Callback(Result);
            }
        });
}

// ---------------------------------------------------------------------------
// Season（8005）：pb → SeasonTypes.h
// ---------------------------------------------------------------------------

namespace
{
    void ConvertSeasonTask(const SeasonService::SeasonTaskInfo& In, FSeasonTaskInfo& Out)
    {
        Out.TaskID = In.task_id();
        Out.TaskName = UTF8_TO_TCHAR(In.task_name().c_str());
        Out.TaskType = In.task_type();
        Out.TargetValue = In.target_value();
        Out.Progress = In.progress();
        Out.bCompleted = In.completed();
    }

    void ConvertLeaderboardEntry(const SeasonService::LeaderboardEntry& In, FLeaderboardEntry& Out)
    {
        Out.SteamID = In.steam_id();
        Out.PlayerName = UTF8_TO_TCHAR(In.player_name().c_str());
        Out.Rank = In.rank();
        Out.FloorReached = In.floor_reached();
        Out.Score = In.score();
    }

    void ConvertCatalogEntry(const CosmeticService::CosmeticCatalogEntry& In, FCosmeticCatalogEntry& Out)
    {
        Out.CosmeticID = UTF8_TO_TCHAR(In.cosmetic_id().c_str());
        Out.ItemDefID = In.itemdefid();
        Out.NameKey = UTF8_TO_TCHAR(In.name_key().c_str());
        Out.SetID = UTF8_TO_TCHAR(In.set_id().c_str());
        Out.Rarity = In.rarity();
        Out.bTradable = In.tradable();
        Out.bMarketable = In.marketable();
        Out.ContentVersion = In.content_version();
    }

    void ConvertCosmeticItem(const CosmeticService::CosmeticItem& In, FCosmeticItem& Out)
    {
        Out.CosmeticID = UTF8_TO_TCHAR(In.cosmetic_id().c_str());
        Out.SteamItemID = In.steam_item_id();
        Out.State = static_cast<ECosmeticState>(In.state());
        Out.GrantID = UTF8_TO_TCHAR(In.grant_id().c_str());
        Out.AcquiredAt = In.acquired_at();
    }

    void ConvertMarketChange(const CosmeticService::MarketChange& In, FMarketChange& Out)
    {
        Out.CosmeticID = UTF8_TO_TCHAR(In.cosmetic_id().c_str());
        Out.SteamItemID = In.steam_item_id();
        Out.OwnerSteamID = In.owner_steam_id();
        Out.ChangedAt = In.changed_at();
    }
}

void UNetworkManager::GetCurrentSeason(TFunction<void(const FNetworkResult&, const FSeasonInfo&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SeasonService.GetCurrentSeason");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Season)] : nullptr;
    std::shared_ptr<SeasonService::SeasonService::Stub> Stub = Rpc ? Rpc->SeasonStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SeasonService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FSeasonInfo());
        }
        return;
    }

    SeasonService::GetCurrentSeasonRequest Request;

    DispatchUnaryRpc<FSeasonInfo>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FSeasonInfo& Out)
        {
            SeasonService::GetCurrentSeasonResponse Response;
            const grpc::Status Status = Stub->GetCurrentSeason(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.SeasonID = Response.season_id();
                Out.SeasonName = UTF8_TO_TCHAR(Response.season_name().c_str());
                Out.StartTime = Response.start_time();
                Out.EndTime = Response.end_time();
                Out.bActive = Response.is_active();
            }
        },
        Callback);
}

void UNetworkManager::GetSeasonTasks(uint64 SteamID, uint32 SeasonID,
    TFunction<void(const FNetworkResult&, const TArray<FSeasonTaskInfo>&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SeasonService.GetSeasonTasks");

    if (SteamID == 0)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("steam_id 为 0"));
        if (Callback)
        {
            Callback(Result, TArray<FSeasonTaskInfo>());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Season)] : nullptr;
    std::shared_ptr<SeasonService::SeasonService::Stub> Stub = Rpc ? Rpc->SeasonStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SeasonService 通道未建立"));
        if (Callback)
        {
            Callback(Result, TArray<FSeasonTaskInfo>());
        }
        return;
    }

    SeasonService::GetSeasonTasksRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_season_id(SeasonID); // 0 = 服务端按当前赛季处理

    DispatchUnaryRpc<TArray<FSeasonTaskInfo>>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, TArray<FSeasonTaskInfo>& Tasks)
        {
            SeasonService::GetSeasonTasksResponse Response;
            const grpc::Status Status = Stub->GetSeasonTasks(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Tasks.Reserve(Response.tasks_size());
                for (int32 Index = 0; Index < Response.tasks_size(); ++Index)
                {
                    FSeasonTaskInfo Task;
                    ConvertSeasonTask(Response.tasks(Index), Task);
                    Tasks.Add(MoveTemp(Task));
                }
            }
        },
        Callback);
}

void UNetworkManager::CompleteTask(uint64 SteamID, uint32 TaskID, TFunction<void(const FNetworkResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SeasonService.CompleteTask");

    if (SteamID == 0 || TaskID == 0)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("steam_id 或 task_id 为 0"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Season)] : nullptr;
    std::shared_ptr<SeasonService::SeasonService::Stub> Stub = Rpc ? Rpc->SeasonStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SeasonService 通道未建立"));
        if (Callback)
        {
            Callback(Result);
        }
        return;
    }

    // 契约没有 idempotency_key：不私自加字段，重复领取由服务端按 task_id 判定，
    // 服务端返回的“已领取”类错误码原样透传
    SeasonService::CompleteTaskRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_task_id(TaskID);

    DispatchUnaryRpc<bool>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, bool&)
        {
            SeasonService::CompleteTaskResponse Response;
            const grpc::Status Status = Stub->CompleteTask(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
        },
        [Callback](const FNetworkResult& Result, const bool&)
        {
            if (Callback)
            {
                Callback(Result);
            }
        });
}

void UNetworkManager::GetLeaderboard(TFunction<void(const FNetworkResult&, const TArray<FLeaderboardEntry>&)> Callback)
{
    static const TCHAR* RpcName = TEXT("SeasonService.GetLeaderboard");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Season)] : nullptr;
    std::shared_ptr<SeasonService::SeasonService::Stub> Stub = Rpc ? Rpc->SeasonStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("SeasonService 通道未建立"));
        if (Callback)
        {
            Callback(Result, TArray<FLeaderboardEntry>());
        }
        return;
    }

    SeasonService::GetLeaderboardRequest Request;

    DispatchUnaryRpc<TArray<FLeaderboardEntry>>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, TArray<FLeaderboardEntry>& Entries)
        {
            SeasonService::GetLeaderboardResponse Response;
            const grpc::Status Status = Stub->GetLeaderboard(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Entries.Reserve(Response.entries_size());
                for (int32 Index = 0; Index < Response.entries_size(); ++Index)
                {
                    FLeaderboardEntry Entry;
                    ConvertLeaderboardEntry(Response.entries(Index), Entry);
                    Entries.Add(MoveTemp(Entry));
                }
            }
        },
        Callback);
}

// ---------------------------------------------------------------------------
// Cosmetic（8006）：7 个 RPC。客户端界面只用只读的 GetCosmeticCatalog / GetCosmeticInventory；
// 服务端未实现该 RPC 时经 MapUnaryResult 透传成 ServiceUnimplemented(-1009)，不产出任何外观数据。
// ---------------------------------------------------------------------------

void UNetworkManager::GetCosmeticCatalog(uint32 ContentVersion,
    TFunction<void(const FNetworkResult&, const FCosmeticCatalog&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CosmeticService.GetCosmeticCatalog");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)] : nullptr;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> Stub = Rpc ? Rpc->CosmeticStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CosmeticService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FCosmeticCatalog());
        }
        return;
    }

    CosmeticService::GetCosmeticCatalogRequest Request;
    Request.set_content_version(ContentVersion);

    DispatchUnaryRpc<FCosmeticCatalog>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FCosmeticCatalog& Out)
        {
            CosmeticService::GetCosmeticCatalogResponse Response;
            const grpc::Status Status = Stub->GetCosmeticCatalog(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.Entries.Reserve(Response.entries_size());
                for (int32 Index = 0; Index < Response.entries_size(); ++Index)
                {
                    FCosmeticCatalogEntry Entry;
                    ConvertCatalogEntry(Response.entries(Index), Entry);
                    Out.Entries.Add(MoveTemp(Entry));
                }
                Out.ContentVersion = Response.content_version();
            }
        },
        Callback);
}

void UNetworkManager::GetCosmeticInventory(uint64 SteamID, uint32 Offset, uint32 Limit,
    TFunction<void(const FNetworkResult&, const FCosmeticInventoryPage&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CosmeticService.GetCosmeticInventory");

    if (SteamID == 0)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("steam_id 为 0"));
        if (Callback)
        {
            Callback(Result, FCosmeticInventoryPage());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)] : nullptr;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> Stub = Rpc ? Rpc->CosmeticStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CosmeticService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FCosmeticInventoryPage());
        }
        return;
    }

    CosmeticService::GetCosmeticInventoryRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_offset(Offset);
    Request.set_limit(Limit);

    DispatchUnaryRpc<FCosmeticInventoryPage>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FCosmeticInventoryPage& Out)
        {
            CosmeticService::GetCosmeticInventoryResponse Response;
            const grpc::Status Status = Stub->GetCosmeticInventory(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.Items.Reserve(Response.items_size());
                for (int32 Index = 0; Index < Response.items_size(); ++Index)
                {
                    FCosmeticItem Item;
                    ConvertCosmeticItem(Response.items(Index), Item);
                    Out.Items.Add(MoveTemp(Item));
                }
                Out.Total = Response.total();
                Out.LastSyncedAt = Response.last_synced_at();
            }
        },
        Callback);
}

void UNetworkManager::GrantCosmetic(uint64 SteamID, const FString& CosmeticID, const FString& RunID, const FString& DropUID,
    const FString& IdempotencyKey, TFunction<void(const FNetworkResult&, const FCosmeticGrantResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CosmeticService.GrantCosmetic");

    if (SteamID == 0 || CosmeticID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("steam_id 或 cosmetic_id 为空"));
        if (Callback)
        {
            Callback(Result, FCosmeticGrantResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)] : nullptr;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> Stub = Rpc ? Rpc->CosmeticStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CosmeticService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FCosmeticGrantResult());
        }
        return;
    }

    CosmeticService::GrantCosmeticRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_cosmetic_id(TCHAR_TO_UTF8(*CosmeticID));
    Request.set_run_id(TCHAR_TO_UTF8(*RunID));
    Request.set_drop_uid(TCHAR_TO_UTF8(*DropUID));
    Request.set_idempotency_key(TCHAR_TO_UTF8(*(IdempotencyKey.IsEmpty() ? NewIdempotencyKey() : IdempotencyKey)));

    DispatchUnaryRpc<FCosmeticGrantResult>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FCosmeticGrantResult& Out)
        {
            CosmeticService::GrantCosmeticResponse Response;
            const grpc::Status Status = Stub->GrantCosmetic(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.GrantID = UTF8_TO_TCHAR(Response.grant_id().c_str());
                Out.SteamItemID = Response.steam_item_id();
                Out.State = static_cast<ECosmeticState>(Response.state());
                Out.bReplayed = Response.replayed();
            }
        },
        Callback);
}

void UNetworkManager::RevokeCosmetic(uint64 SteamID, const FString& GrantID, const FString& Reason,
    const FString& IdempotencyKey, TFunction<void(const FNetworkResult&, const FCosmeticRevokeResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CosmeticService.RevokeCosmetic");

    if (SteamID == 0 || GrantID.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("steam_id 或 grant_id 为空"));
        if (Callback)
        {
            Callback(Result, FCosmeticRevokeResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)] : nullptr;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> Stub = Rpc ? Rpc->CosmeticStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CosmeticService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FCosmeticRevokeResult());
        }
        return;
    }

    CosmeticService::RevokeCosmeticRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_grant_id(TCHAR_TO_UTF8(*GrantID));
    Request.set_reason(TCHAR_TO_UTF8(*Reason));
    Request.set_idempotency_key(TCHAR_TO_UTF8(*(IdempotencyKey.IsEmpty() ? NewIdempotencyKey() : IdempotencyKey)));

    DispatchUnaryRpc<FCosmeticRevokeResult>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FCosmeticRevokeResult& Out)
        {
            CosmeticService::RevokeCosmeticResponse Response;
            const grpc::Status Status = Stub->RevokeCosmetic(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.bRevoked = Response.revoked();
                Out.bReplayed = Response.replayed();
            }
        },
        Callback);
}

void UNetworkManager::SyncInventory(uint64 SteamID, uint32 BatchSize,
    TFunction<void(const FNetworkResult&, const FCosmeticSyncResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CosmeticService.SyncInventory");

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)] : nullptr;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> Stub = Rpc ? Rpc->CosmeticStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CosmeticService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FCosmeticSyncResult());
        }
        return;
    }

    CosmeticService::SyncInventoryRequest Request;
    Request.set_steam_id(SteamID);   // 0 = 批量模式（契约允许）
    Request.set_batch_size(BatchSize);

    DispatchUnaryRpc<FCosmeticSyncResult>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FCosmeticSyncResult& Out)
        {
            CosmeticService::SyncInventoryResponse Response;
            const grpc::Status Status = Stub->SyncInventory(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.SyncedCount = Response.synced_count();
                Out.AddedCount = Response.added_count();
                Out.RemovedCount = Response.removed_count();
                Out.DriftedCount = Response.drifted_count();
                Out.LastSyncedAt = Response.last_synced_at();
            }
        },
        Callback);
}

void UNetworkManager::ReconcileMarket(uint64 SteamID, uint64 WindowStart, uint64 WindowEnd,
    TFunction<void(const FNetworkResult&, const FCosmeticReconcileResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CosmeticService.ReconcileMarket");

    if (WindowEnd <= WindowStart)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("对账窗口非法：window_end 必须大于 window_start"));
        if (Callback)
        {
            Callback(Result, FCosmeticReconcileResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)] : nullptr;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> Stub = Rpc ? Rpc->CosmeticStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CosmeticService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FCosmeticReconcileResult());
        }
        return;
    }

    CosmeticService::ReconcileMarketRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_window_start(WindowStart);
    Request.set_window_end(WindowEnd);

    DispatchUnaryRpc<FCosmeticReconcileResult>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FCosmeticReconcileResult& Out)
        {
            CosmeticService::ReconcileMarketResponse Response;
            const grpc::Status Status = Stub->ReconcileMarket(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.ChangedCount = Response.changed_count();
                Out.Changes.Reserve(Response.changes_size());
                for (int32 Index = 0; Index < Response.changes_size(); ++Index)
                {
                    FMarketChange Change;
                    ConvertMarketChange(Response.changes(Index), Change);
                    Out.Changes.Add(MoveTemp(Change));
                }
            }
        },
        Callback);
}

void UNetworkManager::ApplyRefund(uint64 SteamID, const FString& ExternalRef, const FString& IdempotencyKey,
    TFunction<void(const FNetworkResult&, const FCosmeticRefundResult&)> Callback)
{
    static const TCHAR* RpcName = TEXT("CosmeticService.ApplyRefund");

    if (ExternalRef.IsEmpty())
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::InvalidParameter, RpcName, TEXT("external_ref 为空"));
        if (Callback)
        {
            Callback(Result, FCosmeticRefundResult());
        }
        return;
    }

    std::shared_ptr<GRPCChannel> Channel = Rpc ? Rpc->Channels[static_cast<int32>(ENetworkService::Cosmetic)] : nullptr;
    std::shared_ptr<CosmeticService::CosmeticService::Stub> Stub = Rpc ? Rpc->CosmeticStub : nullptr;
    if (!Channel || !Stub)
    {
        const FNetworkResult Result = MakeRpcError(NetworkError::NotConnected, RpcName, TEXT("CosmeticService 通道未建立"));
        if (Callback)
        {
            Callback(Result, FCosmeticRefundResult());
        }
        return;
    }

    CosmeticService::ApplyRefundRequest Request;
    Request.set_steam_id(SteamID);
    Request.set_external_ref(TCHAR_TO_UTF8(*ExternalRef));
    Request.set_idempotency_key(TCHAR_TO_UTF8(*(IdempotencyKey.IsEmpty() ? NewIdempotencyKey() : IdempotencyKey)));

    DispatchUnaryRpc<FCosmeticRefundResult>(Channel,
        [Stub, Request](grpc::ClientContext& Context, FNetworkResult& Result, FCosmeticRefundResult& Out)
        {
            CosmeticService::ApplyRefundResponse Response;
            const grpc::Status Status = Stub->ApplyRefund(&Context, Request, &Response);
            Result = MapUnaryResult(Status, Response.error_code(), RpcName);
            if (Status.ok())
            {
                Out.GrantID = UTF8_TO_TCHAR(Response.grant_id().c_str());
                Out.State = static_cast<ECosmeticState>(Response.state());
                Out.bReplayed = Response.replayed();
            }
        },
        Callback);
}
