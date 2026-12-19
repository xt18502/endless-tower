#pragma once

#include "CoreMinimal.h"
#include "Network/GatewayTransport.h"

/**
 * service 客户端封装（网关协议 v1）。
 *
 * - 客户端不持有任何业务服务地址，所有调用都走同一条网关连接；
 * - 一次调用 = call 帧：service(proto 服务名) + method(proto rpc 名) + payload(protobuf 请求体字节)；
 * - 网关默认按 /<package>.<service>/<method> 拼 gRPC 路径，本项目 package 与服务同名；
 * - payload 是原始 protobuf 字节：调用方用生成的 pb 代码 SerializeAsString() 得到请求，
 *   响应同理 ParseFromArray()；业务 error_code 在响应消息里，本层只透传、不解析；
 * - 写操作的幂等由 payload 里的 idempotency_key（settlement_id/claim_id/trade_id 等）保证，
 *   网关只做 call.id 的 300s 防重放，重试必须重新构造请求（新 id + 同幂等键）；
 * - 登录不在这里：由 FGatewayTransport::SendAuth 发 auth 帧。
 */
class ENDLESSTOWER_API FServiceClientBase
{
public:
    FServiceClientBase(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport, FString InServiceName);
    virtual ~FServiceClientBase() = default;

    const FString& GetServiceName() const { return ServiceName; }

    /** 通用调用：service 由本客户端固定，Method 为 proto rpc 名 */
    FString Call(const FString& Method, const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const;

    /** 跨服务调用；PathOverride 非空时覆盖网关默认 gRPC 路径 */
    FString CallRaw(
        const FString& Service,
        const FString& Method,
        const TArray<uint8>& Payload,
        FOnGatewayFrame OnResponse,
        const FString& PathOverride = FString()) const;

protected:
    TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Transport;

private:
    FString ServiceName;
};

/** character_growth.proto */
class ENDLESSTOWER_API FCharacterGrowthClient : public FServiceClientBase
{
public:
    explicit FCharacterGrowthClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("CharacterGrowthService")) {}

    FString GetPlayerInfo(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetPlayerInfo"), Payload, MoveTemp(OnResponse)); }
    FString LevelUp(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("LevelUp"), Payload, MoveTemp(OnResponse)); }
    FString AllocateAttribute(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("AllocateAttribute"), Payload, MoveTemp(OnResponse)); }
    FString ResetAttribute(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ResetAttribute"), Payload, MoveTemp(OnResponse)); }
    FString GetSeasonInfo(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetSeasonInfo"), Payload, MoveTemp(OnResponse)); }
    FString ResetSeasonData(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ResetSeasonData"), Payload, MoveTemp(OnResponse)); }
};

/** skill_system.proto */
class ENDLESSTOWER_API FSkillSystemClient : public FServiceClientBase
{
public:
    explicit FSkillSystemClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("SkillSystemService")) {}

    FString GetPlayerSkills(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetPlayerSkills"), Payload, MoveTemp(OnResponse)); }
    FString EquipSkill(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("EquipSkill"), Payload, MoveTemp(OnResponse)); }
    FString UpgradeSkill(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("UpgradeSkill"), Payload, MoveTemp(OnResponse)); }
    FString UpdateProficiency(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("UpdateProficiency"), Payload, MoveTemp(OnResponse)); }
    FString GetSkillInfo(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetSkillInfo"), Payload, MoveTemp(OnResponse)); }
    FString GetSkillTags(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetSkillTags"), Payload, MoveTemp(OnResponse)); }
    FString ResetSeasonSkills(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ResetSeasonSkills"), Payload, MoveTemp(OnResponse)); }
};

/** tower_climb.proto */
class ENDLESSTOWER_API FTowerClimbClient : public FServiceClientBase
{
public:
    explicit FTowerClimbClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("TowerClimbService")) {}

    FString GetTowerProgress(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetTowerProgress"), Payload, MoveTemp(OnResponse)); }
    FString GenerateFloor(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GenerateFloor"), Payload, MoveTemp(OnResponse)); }
    FString ReportFloorLayout(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ReportFloorLayout"), Payload, MoveTemp(OnResponse)); }
    FString CompleteFloor(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("CompleteFloor"), Payload, MoveTemp(OnResponse)); }
    FString SaveProgress(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("SaveProgress"), Payload, MoveTemp(OnResponse)); }
    FString GetFloorReward(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetFloorReward"), Payload, MoveTemp(OnResponse)); }
    FString ResetSeasonProgress(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ResetSeasonProgress"), Payload, MoveTemp(OnResponse)); }
};

/**
 * combat.proto。
 * CombatService 与 TowerClimbService 注册在同一进程（8003），网关默认路由表里只有 TowerClimbService，
 * 因此 service 填 TowerClimbService，并用 path 覆盖成 /CombatService.CombatService/<method>。
 */
class ENDLESSTOWER_API FCombatClient : public FServiceClientBase
{
public:
    explicit FCombatClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("TowerClimbService")) {}

    FString BeginCombat(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return CallCombat(TEXT("BeginCombat"), Payload, MoveTemp(OnResponse)); }
    FString SubmitCombatResult(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return CallCombat(TEXT("SubmitCombatResult"), Payload, MoveTemp(OnResponse)); }
    FString GetCombatSettlement(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return CallCombat(TEXT("GetCombatSettlement"), Payload, MoveTemp(OnResponse)); }

private:
    FString CallCombat(const FString& Method, const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const
    {
        return CallRaw(GetServiceName(), Method, Payload, MoveTemp(OnResponse),
                       FString::Printf(TEXT("/CombatService.CombatService/%s"), *Method));
    }
};

/** skill_resonance.proto */
class ENDLESSTOWER_API FSkillResonanceClient : public FServiceClientBase
{
public:
    explicit FSkillResonanceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("SkillResonanceService")) {}

    FString CheckResonance(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("CheckResonance"), Payload, MoveTemp(OnResponse)); }
    FString GetResonanceList(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetResonanceList"), Payload, MoveTemp(OnResponse)); }
    FString GetResonanceBonus(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetResonanceBonus"), Payload, MoveTemp(OnResponse)); }
    FString ResetSeasonCodex(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ResetSeasonCodex"), Payload, MoveTemp(OnResponse)); }
};

/** season.proto */
class ENDLESSTOWER_API FSeasonClient : public FServiceClientBase
{
public:
    explicit FSeasonClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("SeasonService")) {}

    FString GetCurrentSeason(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetCurrentSeason"), Payload, MoveTemp(OnResponse)); }
    FString GetSeasonTasks(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetSeasonTasks"), Payload, MoveTemp(OnResponse)); }
    FString CompleteTask(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("CompleteTask"), Payload, MoveTemp(OnResponse)); }
    FString GetLeaderboard(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetLeaderboard"), Payload, MoveTemp(OnResponse)); }
    FString AddSeasonPoints(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("AddSeasonPoints"), Payload, MoveTemp(OnResponse)); }
    FString GetSeasonSnapshot(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetSeasonSnapshot"), Payload, MoveTemp(OnResponse)); }
    FString ClaimReward(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ClaimReward"), Payload, MoveTemp(OnResponse)); }
    FString GetClaimState(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetClaimState"), Payload, MoveTemp(OnResponse)); }
    FString FreezeSeason(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("FreezeSeason"), Payload, MoveTemp(OnResponse)); }
    FString SnapshotRanking(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("SnapshotRanking"), Payload, MoveTemp(OnResponse)); }
    FString GenerateRewardClaims(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GenerateRewardClaims"), Payload, MoveTemp(OnResponse)); }
    FString OpenNextSeason(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("OpenNextSeason"), Payload, MoveTemp(OnResponse)); }
};

/** trading.proto */
class ENDLESSTOWER_API FTradingClient : public FServiceClientBase
{
public:
    explicit FTradingClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("TradingService")) {}

    FString CreateListing(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("CreateListing"), Payload, MoveTemp(OnResponse)); }
    FString CancelListing(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("CancelListing"), Payload, MoveTemp(OnResponse)); }
    FString GetListings(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetListings"), Payload, MoveTemp(OnResponse)); }
    FString PurchaseItem(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("PurchaseItem"), Payload, MoveTemp(OnResponse)); }
};

/** item.proto */
class ENDLESSTOWER_API FItemClient : public FServiceClientBase
{
public:
    explicit FItemClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("ItemService")) {}

    FString GetInventory(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetInventory"), Payload, MoveTemp(OnResponse)); }
    FString GrantItems(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GrantItems"), Payload, MoveTemp(OnResponse)); }
    FString ConsumeItems(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ConsumeItems"), Payload, MoveTemp(OnResponse)); }
    FString GetCurrency(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetCurrency"), Payload, MoveTemp(OnResponse)); }
    FString AddCurrency(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("AddCurrency"), Payload, MoveTemp(OnResponse)); }
    FString ConsumeCurrency(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ConsumeCurrency"), Payload, MoveTemp(OnResponse)); }
    FString LockInstance(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("LockInstance"), Payload, MoveTemp(OnResponse)); }
    FString UnlockInstance(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("UnlockInstance"), Payload, MoveTemp(OnResponse)); }
    FString ResetSeasonInventory(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ResetSeasonInventory"), Payload, MoveTemp(OnResponse)); }
};

/** steam.proto */
class ENDLESSTOWER_API FSteamClient : public FServiceClientBase
{
public:
    explicit FSteamClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("SteamService")) {}

    FString ValidateSession(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ValidateSession"), Payload, MoveTemp(OnResponse)); }
    FString UnlockAchievement(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("UnlockAchievement"), Payload, MoveTemp(OnResponse)); }
    FString UpdateLeaderboard(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("UpdateLeaderboard"), Payload, MoveTemp(OnResponse)); }
    FString SyncCloudSave(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("SyncCloudSave"), Payload, MoveTemp(OnResponse)); }
};

/** anti_cheat.proto */
class ENDLESSTOWER_API FAntiCheatClient : public FServiceClientBase
{
public:
    explicit FAntiCheatClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("AntiCheatService")) {}

    FString ReportPlayerAction(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ReportPlayerAction"), Payload, MoveTemp(OnResponse)); }
    FString CheckPlayerStatus(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("CheckPlayerStatus"), Payload, MoveTemp(OnResponse)); }
    FString ReportCheater(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("ReportCheater"), Payload, MoveTemp(OnResponse)); }
    FString GetViolationRecords(const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const { return Call(TEXT("GetViolationRecords"), Payload, MoveTemp(OnResponse)); }
};
