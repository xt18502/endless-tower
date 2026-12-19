#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Network/GatewayTransport.h"

/**
 * service 客户端封装基类。
 *
 * 客户端不再持有任何业务服务地址：所有请求都经同一条网关连接（GatewayTransport）发出，
 * 消息号 = 前缀 + "." + 方法名。回调由传输层统一切回 GameThread 后投递。
 *
 * 消息号前缀的大小写风格在文档里并不统一（`Tower.GenerateFloor` vs `tower.getProgress`），
 * 这里逐个服务按各自详细设计文档中登记的字面量拼接，不做大小写转换；
 * 未登记消息号的接口（Trade/Item/AntiCheat 的其余接口）走 Call()，待契约确认后补常量。
 */
class ENDLESSTOWER_API FServiceClientBase
{
public:
    FServiceClientBase(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport, FString InMessagePrefix);
    virtual ~FServiceClientBase() = default;

    const FString& GetMessagePrefix() const { return MessagePrefix; }

    FString MakeMessageId(const FString& Method) const;

    /** 通用入口：文档未登记消息号的接口使用（消息号由调用方给出完整字面量） */
    int32 CallRaw(const FString& MessageId, const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse) const;

protected:
    /** 同服务内按「前缀.方法」拼消息号 */
    int32 Call(const FString& Method, const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse) const;

    TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Transport;

private:
    FString MessagePrefix;
};

/** 登录鉴权：Auth.Login（Doc/概要设计/…（可落地版）5.2） */
class ENDLESSTOWER_API FAuthServiceClient : public FServiceClientBase
{
public:
    explicit FAuthServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("Auth")) {}

    /** Steam 会话票据登录；票据由 Steamworks SDK 获取（当前插件关闭，暂不可用） */
    int32 Login(const FString& AuthSessionTicket, FOnGatewayResponse OnResponse);
};

/** 角色成长：Role.LevelUp（Doc/概要设计/…（可落地版）5.2） */
class ENDLESSTOWER_API FCharacterServiceClient : public FServiceClientBase
{
public:
    explicit FCharacterServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("Role")) {}

    /** 请求体只带当前经验值，steam_id 由网关从会话令牌注入 */
    int32 LevelUp(int64 CurrentExp, FOnGatewayResponse OnResponse);
};

/** 技能体系：skill.*（Doc/详细设计/…技能体系模块（优化）5.1） */
class ENDLESSTOWER_API FSkillServiceClient : public FServiceClientBase
{
public:
    explicit FSkillServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("skill")) {}

    int32 GetLibrary(FOnGatewayResponse OnResponse);
    int32 Unlock(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 Equip(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 BuildSave(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 BuildShare(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 BuildImport(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 ProficiencyQuery(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
};

/** 爬塔/战斗：tower.*、combat.*（爬塔（优化）5.1、战斗模块 1.5） */
class ENDLESSTOWER_API FTowerServiceClient : public FServiceClientBase
{
public:
    explicit FTowerServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("tower")) {}

    int32 GetProgress(FOnGatewayResponse OnResponse);

    /** 请求字段口径见 Doc/概要设计/…（可落地版）5.2；PCG 版本用于服务端校验 */
    int32 GenerateFloor(int32 FloorNumber, const TArray<FString>& PlayerTags, const FString& PcgVersion, FOnGatewayResponse OnResponse);
    int32 ReportLayout(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 EnterFloor(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 CompleteFloor(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
};

class ENDLESSTOWER_API FCombatServiceClient : public FServiceClientBase
{
public:
    explicit FCombatServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("combat")) {}

    int32 Begin(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 Submit(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
};

/** 赛季：season.*（赛季制（优化）4.1） */
class ENDLESSTOWER_API FSeasonServiceClient : public FServiceClientBase
{
public:
    explicit FSeasonServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("season")) {}

    int32 GetInfo(FOnGatewayResponse OnResponse);
    int32 GetPoints(FOnGatewayResponse OnResponse);
    int32 GetRanking(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 ClaimReward(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
    int32 GetClaimState(FOnGatewayResponse OnResponse);
};

/** 交易：Trade.List（Doc/概要设计/…（可落地版）5.2；其余消息号文档未登记） */
class ENDLESSTOWER_API FTradeServiceClient : public FServiceClientBase
{
public:
    explicit FTradeServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("Trade")) {}

    int32 List(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse);
};

/** 道具：文档未登记对外消息号，暂只提供 CallRaw */
class ENDLESSTOWER_API FItemServiceClient : public FServiceClientBase
{
public:
    explicit FItemServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("item")) {}
};

/** Steam：steam.*（Steam 平台适配（优化）5.x） */
class ENDLESSTOWER_API FSteamServiceClient : public FServiceClientBase
{
public:
    explicit FSteamServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("steam")) {}

    int32 GetLoginTicket(FOnGatewayResponse OnResponse);
    int32 GetAchievements(FOnGatewayResponse OnResponse);
    int32 GetFriends(FOnGatewayResponse OnResponse);
    int32 GetOverlayState(FOnGatewayResponse OnResponse);
};

/** 反作弊：文档未登记对外消息号，暂只提供 CallRaw */
class ENDLESSTOWER_API FAntiCheatServiceClient : public FServiceClientBase
{
public:
    explicit FAntiCheatServiceClient(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport)
        : FServiceClientBase(MoveTemp(InTransport), TEXT("antiCheat")) {}
};
