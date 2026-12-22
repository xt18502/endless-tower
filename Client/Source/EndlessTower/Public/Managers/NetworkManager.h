#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Network/NetworkTypes.h"
#include "NetworkManager.generated.h"

// ---------------------------------------------------------------------------
// 响应数据结构：必须在 UNetworkManager 之前定义，回调签名需要完整类型。
// 真正的 proto 结构体由 protoc 从 Server/Common/proto 生成，不在此手写。
// ---------------------------------------------------------------------------
struct FSkillInfo
{
    uint32 SkillID = 0;
    uint32 Level = 0;
    uint32 Proficiency = 0;
    bool bIsEquipped = false;
    uint32 SlotIndex = 0;
};

struct FFloorInfo
{
    int32 FloorNumber = 0;
    int32 FloorType = 0;
    int32 RoomCount = 0;
    int32 Difficulty = 0;
    int32 RecommendedPower = 0;
    TArray<uint32> MonsterIDs;
    TArray<uint32> ItemIDs;
};

struct FSeasonInfo
{
    int32 SeasonID = 0;
    FString SeasonName;
    int64 StartTime = 0;
    int64 EndTime = 0;
    bool bIsActive = false;
};

struct FLeaderboardEntry
{
    uint64 SteamID = 0;
    FString PlayerName;
    int32 Rank = 0;
    int32 FloorReached = 0;
    int32 Score = 0;
};

struct FListingInfo
{
    uint64 ListingID = 0;
    uint64 SellerID = 0;
    uint32 ItemID = 0;
    uint32 Price = 0;
    int32 Status = 0;
};

UCLASS()
class ENDLESSTOWER_API UNetworkManager : public UObject
{
    GENERATED_BODY()

public:
    virtual ~UNetworkManager() override;

    bool Initialize();
    void Shutdown();

    // 连接：为 8001–8008 每个服务各建一条 gRPC channel 与对应 stub。
    // ServerHost 只接受主机名/IP，端口固定按服务映射（见 GetServicePort）。
    // 建链不阻塞；服务是否真的可达用 IsServiceReady / WaitForServiceReady 查询。
    bool ConnectToServer(const FString& ServerHost);
    void Disconnect();
    bool IsConnected() const;

    bool IsServiceReady(ENetworkService Service) const;
    bool WaitForServiceReady(ENetworkService Service, int32 TimeoutMs);

    static int32 GetServicePort(ENetworkService Service);
    static FString GetServiceName(ENetworkService Service);
    FString GetServiceAddress(ENetworkService Service) const;
    FString GetServiceAddress(const FString& ServiceName) const;

    // -----------------------------------------------------------------------
    // 业务接口：本轮只交付传输层骨架，不发起 RPC、不返回假数据。
    // 所有回调都以 FNetworkResult 回传 error_code：
    //   未连接 -> NetworkError::NotConnected；已连接但业务未接入 -> NetworkError::Unimplemented。
    // 后续接入真实调用时，把响应的 error_code 原样塞进 FNetworkResult::ErrorCode 即可。
    // -----------------------------------------------------------------------

    // Character growth（8001）
    void GetPlayerInfo(uint64 SteamID, TFunction<void(const FNetworkResult&, const FString&)> Callback);
    void LevelUp(uint64 SteamID, uint64 CurrentExp, uint64 AddExp, TFunction<void(const FNetworkResult&, int32)> Callback);
    void AllocateAttribute(uint64 SteamID, const FString& AttributeType, uint32 Points, TFunction<void(const FNetworkResult&)> Callback);

    // Skill system（8002）
    void GetPlayerSkills(uint64 SteamID, TFunction<void(const FNetworkResult&, const TArray<FSkillInfo>&)> Callback);
    void EquipSkill(uint64 SteamID, uint32 SkillID, uint32 SlotIndex, bool Equip, TFunction<void(const FNetworkResult&)> Callback);
    void UpdateProficiency(uint64 SteamID, uint32 SkillID, uint32 Exp, TFunction<void(const FNetworkResult&, uint32, uint32)> Callback);

    // Tower climb（8003）
    void GetTowerProgress(uint64 SteamID, TFunction<void(const FNetworkResult&, int32, int32)> Callback);
    void GenerateFloor(uint64 SteamID, int32 FloorNumber, const TArray<FString>& PlayerTags, TFunction<void(const FNetworkResult&, const FFloorInfo&)> Callback);
    void CompleteFloor(uint64 SteamID, int32 FloorNumber, bool Victory, TFunction<void(const FNetworkResult&, int32, int32)> Callback);

    // Season（8005）
    void GetCurrentSeason(TFunction<void(const FNetworkResult&, const FSeasonInfo&)> Callback);
    void GetLeaderboard(TFunction<void(const FNetworkResult&, const TArray<FLeaderboardEntry>&)> Callback);

    // 交易相关：服务端 8006 已由 TradingService 换成 CosmeticService，
    // trading.proto 仅保留契约定义，这里的方法先留签名，等与架构师确认去留。
    void GetListings(TFunction<void(const FNetworkResult&, const TArray<FListingInfo>&)> Callback);
    void CreateListing(uint64 SellerID, uint32 ItemID, uint32 Price, TFunction<void(const FNetworkResult&, uint64)> Callback);
    void PurchaseItem(uint64 ListingID, uint64 BuyerID, uint32 Price, TFunction<void(const FNetworkResult&, uint32)> Callback);

    // Anti-cheat（8008）
    void ReportPlayerAction(uint64 SteamID, const FString& ActionType, uint32 Value, TFunction<void(const FNetworkResult&, bool)> Callback);

private:
    // 全部 channel 与 stub，定义在 .cpp，避免生成的 proto 头文件泄漏到公共头。
    // 这里刻意用裸指针而不是 TUniquePtr：TUniquePtr 的析构在任意使用该头的 TU 里都可能被实例化，
    // 而 FRpcClientState 在本头里是不完整类型，MSVC 会直接报 C2027。
    struct FRpcClientState;
    FRpcClientState* Rpc = nullptr;

    FString ServerHost = TEXT("127.0.0.1");
    bool bConnected = false;

    void ResetRpcState();
    bool CreateStubs();
    FNetworkResult MakePendingResult(const TCHAR* RpcName) const;
};
