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

    template <typename StubType>
    std::unique_ptr<StubType> MakeStubFromChannel(const TUniquePtr<GRPCChannel>& Channel)
    {
        if (!Channel)
        {
            return nullptr;
        }
        return std::make_unique<StubType>(Channel->GetChannel());
    }
}

// 所有 channel 与 stub 集中在这里，避免生成的 proto 头文件被公共头包含。
struct UNetworkManager::FRpcClientState
{
    TUniquePtr<GRPCChannel> Channels[NumNetworkServices];

    std::unique_ptr<CharacterGrowthService::CharacterGrowthService::Stub> CharacterGrowthStub;
    std::unique_ptr<SkillSystemService::SkillSystemService::Stub> SkillSystemStub;
    std::unique_ptr<TowerClimbService::TowerClimbService::Stub> TowerClimbStub;
    // MatchmakingService 与 TowerClimbService 同进程同端口（8003），共用一条 channel
    std::unique_ptr<TowerClimbService::MatchmakingService::Stub> MatchmakingStub;
    std::unique_ptr<ItemService::ItemService::Stub> ItemStub;
    std::unique_ptr<SeasonService::SeasonService::Stub> SeasonStub;
    std::unique_ptr<CosmeticService::CosmeticService::Stub> CosmeticStub;
    std::unique_ptr<SteamService::SteamService::Stub> SteamStub;
    std::unique_ptr<AntiCheatService::AntiCheatService::Stub> AntiCheatStub;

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

        for (TUniquePtr<GRPCChannel>& Channel : Channels)
        {
            Channel.Reset();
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

        TUniquePtr<GRPCChannel> Channel = MakeUnique<GRPCChannel>();
        std::string Error;
        if (!Channel->Connect(Config, Error))
        {
            UE_LOG(LogTemp, Error, TEXT("[Network] %s (%s) 通道创建失败：%s"),
                *GetServiceName(Service), *GetServiceAddress(Service), UTF8_TO_TCHAR(Error.c_str()));
            continue;
        }

        Rpc->Channels[Index] = MoveTemp(Channel);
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

void UNetworkManager::GetCurrentSeason(TFunction<void(const FNetworkResult&, const FSeasonInfo&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("SeasonService.GetCurrentSeason")), FSeasonInfo());
    }
}

void UNetworkManager::GetLeaderboard(TFunction<void(const FNetworkResult&, const TArray<FLeaderboardEntry>&)> Callback)
{
    if (Callback)
    {
        Callback(MakePendingResult(TEXT("SeasonService.GetLeaderboard")), TArray<FLeaderboardEntry>());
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
