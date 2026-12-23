#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Network/NetworkTypes.h"
#include "Network/ItemTypes.h"
#include "Network/MatchTypes.h"
#include "Network/SeasonTypes.h"
#include "Network/CosmeticTypes.h"
#include "Network/ProgressionTypes.h"
#include "Network/ReportTypes.h"
#include "Network/SteamTypes.h"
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

    // 交易相关：服务端 8006 已由 TradingService 换成 CosmeticService，
    // trading.proto 仅保留契约定义，这里的方法先留签名，等与架构师确认去留。
    void GetListings(TFunction<void(const FNetworkResult&, const TArray<FListingInfo>&)> Callback);
    void CreateListing(uint64 SellerID, uint32 ItemID, uint32 Price, TFunction<void(const FNetworkResult&, uint64)> Callback);
    void PurchaseItem(uint64 ListingID, uint64 BuyerID, uint32 Price, TFunction<void(const FNetworkResult&, uint32)> Callback);

    // Anti-cheat（8008）
    void ReportPlayerAction(uint64 SteamID, const FString& ActionType, uint32 Value, TFunction<void(const FNetworkResult&, bool)> Callback);

    // -----------------------------------------------------------------------
    // Item（8004）：已接真实 RPC，生成的 pb 结构在 .cpp 里映射到 ItemTypes.h 的客户端结构。
    // 回调都在 game thread 上触发；error_code 原样透传服务端响应，
    // 传输层失败用 NetworkError 区间，二者不混用。本轮不铺界面。
    // -----------------------------------------------------------------------

    // 按页签拉取背包（塔之石 / 消耗品 / 材料），带 offset/limit 分页
    void GetInventory(uint64 SteamID, EInventoryTab Tab, uint32 Offset, uint32 Limit,
        TFunction<void(const FNetworkResult&, const FInventoryPage&)> Callback);

    // 邮件列表；IncludeExpired=true 时包含已过期邮件
    void GetMailbox(uint64 SteamID, uint32 Offset, uint32 Limit, bool bIncludeExpired,
        TFunction<void(const FNetworkResult&, const FMailboxPage&)> Callback);

    // 领取邮件：MailID 为空表示一键领取全部可领；IdempotencyKey 为空时自动生成
    void ClaimMail(uint64 SteamID, const FString& MailID, const FString& IdempotencyKey,
        TFunction<void(const FNetworkResult&, const FMailClaimResult&)> Callback);

    // 塔门状态；TowerID 不能为空
    void GetTowerGateStatus(uint64 SteamID, const FString& TowerID,
        TFunction<void(const FNetworkResult&, const TArray<FTowerGateStatus>&)> Callback);

    // 解锁塔门：CollectedFragments 为客户端上报的已集碎片数，
    // 与服务端记录不一致时服务端返回 GATE_SHARD_MISMATCH（客户端原样透传）；
    // IdempotencyKey 为空时自动生成，重放时 bReplayed=true 且不重复扣碎片。
    void UnlockTowerGate(uint64 SteamID, const FString& TowerID, uint32 GateID, uint32 CollectedFragments,
        const FString& IdempotencyKey, TFunction<void(const FNetworkResult&, const FTowerGateStatus&, bool)> Callback);

    // -----------------------------------------------------------------------
    // Matchmaking / 黑名单（8003）：真实 RPC，pb 结构映射到 MatchTypes.h。
    // 客户端前置校验（不合法或未到时间的请求不发出，返回 NetworkError::InvalidParameter /
    // CooldownActive）：party_size 1–4、无限塔必须带 party_id、取消后 30 s 冷却、重试间隔 10 s。
    // 服务端返回的错误码（MATCH_COOLDOWN / MATCH_RETRY_TOO_SOON / MATCH_FRIENDS_ONLY 等）原样透传。
    // -----------------------------------------------------------------------
    void CreateMatchTicket(uint64 SteamID, const FMatchTicketRequest& Request,
        TFunction<void(const FNetworkResult&, const FMatchTicketResult&)> Callback);
    void CancelMatchTicket(uint64 SteamID, const FString& TicketID,
        TFunction<void(const FNetworkResult&)> Callback);
    void GetMatchStatus(uint64 SteamID, const FString& TicketID,
        TFunction<void(const FNetworkResult&, const FMatchStatusResult&)> Callback);
    void RespondMatchFound(uint64 SteamID, const FString& MatchID, bool bAccepted,
        TFunction<void(const FNetworkResult&, const FMatchAcceptResult&)> Callback);

    // 拉黑：BlockPlayer / UnblockPlayer / GetBlocklist（TowerClimbService，同 8003 通道）
    void BlockPlayer(uint64 SteamID, uint64 TargetSteamID, const FString& Reason,
        TFunction<void(const FNetworkResult&, const FBlockEntry&)> Callback);
    void UnblockPlayer(uint64 SteamID, uint64 TargetSteamID,
        TFunction<void(const FNetworkResult&)> Callback);
    void GetBlocklist(uint64 SteamID,
        TFunction<void(const FNetworkResult&, const TArray<FBlockEntry>&)> Callback);

    // -----------------------------------------------------------------------
    // Season（8005）：season.proto 的 4 个 RPC，pb 映射到 SeasonTypes.h，error_code 原样透传。
    // 说明：CompleteTask 的契约里没有 idempotency_key 字段（不私自加字段、不改协议），
    // 重复领取是否生效由服务端按 task_id 判定，客户端只做 task_id 非 0 的校验。
    // -----------------------------------------------------------------------
    void GetCurrentSeason(TFunction<void(const FNetworkResult&, const FSeasonInfo&)> Callback);
    void GetSeasonTasks(uint64 SteamID, uint32 SeasonID,
        TFunction<void(const FNetworkResult&, const TArray<FSeasonTaskInfo>&)> Callback);
    void CompleteTask(uint64 SteamID, uint32 TaskID, TFunction<void(const FNetworkResult&)> Callback);
    void GetLeaderboard(TFunction<void(const FNetworkResult&, const TArray<FLeaderboardEntry>&)> Callback);

    // -----------------------------------------------------------------------
    // Cosmetic（8006）：cosmetic.proto 的 7 个 RPC 全部接上。
    // 客户端界面只用只读的 GetCosmeticCatalog / GetCosmeticInventory；
    // Grant/Revoke/Sync/Reconcile/Refund 在 proto 里标注为仅内部服务与 Steam 回调，
    // 不作为玩法入口，客户端直连会被服务端拒绝（状态如实透传）。
    // 服务端未实现时 gRPC UNIMPLEMENTED 透传成 NetworkError::ServiceUnimplemented(-1009)，
    // 界面据此显示“未开放”，不伪造任何外观数据。
    // -----------------------------------------------------------------------
    void GetCosmeticCatalog(uint32 ContentVersion,
        TFunction<void(const FNetworkResult&, const FCosmeticCatalog&)> Callback);
    void GetCosmeticInventory(uint64 SteamID, uint32 Offset, uint32 Limit,
        TFunction<void(const FNetworkResult&, const FCosmeticInventoryPage&)> Callback);
    void GrantCosmetic(uint64 SteamID, const FString& CosmeticID, const FString& RunID, const FString& DropUID,
        const FString& IdempotencyKey, TFunction<void(const FNetworkResult&, const FCosmeticGrantResult&)> Callback);
    void RevokeCosmetic(uint64 SteamID, const FString& GrantID, const FString& Reason,
        const FString& IdempotencyKey, TFunction<void(const FNetworkResult&, const FCosmeticRevokeResult&)> Callback);
    void SyncInventory(uint64 SteamID, uint32 BatchSize,
        TFunction<void(const FNetworkResult&, const FCosmeticSyncResult&)> Callback);
    void ReconcileMarket(uint64 SteamID, uint64 WindowStart, uint64 WindowEnd,
        TFunction<void(const FNetworkResult&, const FCosmeticReconcileResult&)> Callback);
    void ApplyRefund(uint64 SteamID, const FString& ExternalRef, const FString& IdempotencyKey,
        TFunction<void(const FNetworkResult&, const FCosmeticRefundResult&)> Callback);

    // -----------------------------------------------------------------------
    // 8001 突破 / 8002 变体解锁：真实 RPC。
    // 前置校验（不通过不发请求）：突破点必须是 60/70/80/90/100/110 且目标等级 = 当前等级 + 10，
    // 材料条数与节点消耗 2/3/2/3/2/3 一致且全部是塔之心核 3001；
    // 变体只校验 skill_id/variant_id 非 0，材料是否足够与扣减全部由服务端判定。
    // -----------------------------------------------------------------------
    void Breakthrough(uint64 SteamID, uint32 CurrentLevel, uint32 TargetLevel,
        const TArray<uint32>& MaterialItemIDs,
        TFunction<void(const FNetworkResult&, const FBreakthroughResult&)> Callback);
    void UnlockVariant(uint64 SteamID, const FVariantUnlockRequest& Request,
        TFunction<void(const FNetworkResult&, const FVariantUnlockResult&)> Callback);

    // -----------------------------------------------------------------------
    // 8007 Steam：ValidateSession / UnlockAchievement / UpdateLeaderboard / SyncCloudSave。
    // 空 token / 空成就 id / 空榜单名 / 空存档内容都在客户端拦下。
    // -----------------------------------------------------------------------
    void ValidateSession(uint64 SteamID, const FString& SessionToken,
        TFunction<void(const FNetworkResult&, const FSteamSessionResult&)> Callback);
    void UnlockAchievement(uint64 SteamID, const FString& AchievementID,
        TFunction<void(const FNetworkResult&)> Callback);
    void UpdateLeaderboard(uint64 SteamID, const FString& LeaderboardName, int32 Score,
        TFunction<void(const FNetworkResult&)> Callback);
    void SyncCloudSave(uint64 SteamID, const FString& SaveData,
        TFunction<void(const FNetworkResult&)> Callback);

    // -----------------------------------------------------------------------
    // 8008 举报与申诉：SubmitReport / GetReportStatus / SubmitAppeal。
    // 前置校验：违规类型只能是 1–4，证据类型只能是 DS 事件流(1)/战斗日志(2)（录像服务端不收），
    // 被举报人不能是自己或 0，举报与申诉都必须填原因。服务端错误码（REPORT_EVIDENCE_INVALID 等）原样透传。
    // -----------------------------------------------------------------------
    void SubmitReport(const FReportSubmitRequest& Request,
        TFunction<void(const FNetworkResult&, const FReportSubmitResult&)> Callback);
    void GetReportStatus(uint64 ReporterID, const FString& TicketID,
        TFunction<void(const FNetworkResult&, const FReportTicket&, bool)> Callback);
    void SubmitAppeal(const FAppealRequest& Request,
        TFunction<void(const FNetworkResult&, const FAppealResult&)> Callback);

    // -----------------------------------------------------------------------
    // 8004 使用道具：UseItem（instance_id + count）。
    // ConsumeItems 是服务端内部原子扣减接口，客户端不主动调用。
    // -----------------------------------------------------------------------
    void UseItem(uint64 SteamID, const FString& InstanceID, uint32 Count,
        TFunction<void(const FNetworkResult&)> Callback);

private:
    // 全部 channel 与 stub，定义在 .cpp，避免生成的 proto 头文件泄漏到公共头。
    // 这里刻意用裸指针而不是 TUniquePtr：TUniquePtr 的析构在任意使用该头的 TU 里都可能被实例化，
    // 而 FRpcClientState 在本头里是不完整类型，MSVC 会直接报 C2027。
    struct FRpcClientState;
    FRpcClientState* Rpc = nullptr;

    FString ServerHost = TEXT("127.0.0.1");
    bool bConnected = false;

    // 匹配节流时间戳（FPlatformTime::Seconds，0 表示从未发生）：
    // 取消冷却从“取消请求发出”开始计时，重试间隔从“建票请求发出”开始计时。
    double LastMatchCreateSeconds = 0.0;
    double LastMatchCancelSeconds = 0.0;

    void ResetRpcState();
    bool CreateStubs();
    FNetworkResult MakePendingResult(const TCHAR* RpcName) const;
};
