#pragma once

#include "CoreMinimal.h"

// 匹配相关客户端约束。
// 来源：《社交与联机体验详细设计》S-18 / §7（匹配超时 60 s、重试间隔 10 s、取消后冷却 30 s）
// 与 tower_climb.proto 的 MatchmakingService 注释（party_size 1–4，满员才开）。
// 客户端只做前置校验挡住明显非法/未到时间的请求；服务端仍会返回 MATCH_COOLDOWN /
// MATCH_RETRY_TOO_SOON 等错误码，这些错误码原样透传，不在客户端改写。
constexpr int32 MatchMinPartySize = 1;
constexpr int32 MatchMaxPartySize = 4;
constexpr double MatchRetryIntervalSeconds = 10.0;
constexpr double MatchCancelCooldownSeconds = 30.0;
constexpr double MatchTimeoutSeconds = 60.0;

enum class EMatchMode : uint8
{
    Normal = 0,         // 普通
    SeasonInfinite = 1, // 赛季无限
    Custom = 2          // 自定义
};

enum class EMatchTicketStatus : uint8
{
    Queuing = 0,
    Matched = 1,
    Cancelled = 2,
    Expired = 3
};

// CreateMatchTicket 入参（客户端结构，发请求前由 NetworkManager 做前置校验）
struct FMatchTicketRequest
{
    uint32 TowerFloor = 0;
    uint32 PartySize = MatchMinPartySize;
    uint32 PowerScore = 0;
    TArray<uint32> SelectedTags;
    FString TowerID;
    uint32 StartFloor = 0;
    EMatchMode Mode = EMatchMode::Normal;
    // 已有队伍时携带；无限塔（SeasonInfinite）必填，空串表示单独排队
    FString PartyID;
};

struct FMatchTicket
{
    FString TicketID;
    uint64 SteamID = 0;
    uint32 TowerFloor = 0;
    uint32 PartySize = 0;
    uint32 PowerScore = 0;
    TArray<uint32> SelectedTags;
    int64 CreatedAt = 0;
    int64 ExpiresAt = 0;
    EMatchTicketStatus Status = EMatchTicketStatus::Queuing;
    FString TowerID;
    uint32 StartFloor = 0;
    EMatchMode Mode = EMatchMode::Normal;
    FString PartyID;
};

struct FMatchFound
{
    FString MatchID;
    FString TicketID;
    uint32 TowerFloor = 0;
    TArray<uint64> SteamIDs;
    FString AssignedRegion;
    int64 ConfirmDeadline = 0;
    FString ResultSig;
};

struct FMatchmakingRestriction
{
    uint64 SteamID = 0;
    FString RestrictionID;
    uint32 ReasonCode = 0;
    int64 StartAt = 0;
    int64 EndAt = 0;
    bool bMatchmakingBanned = false;
};

// CreateMatchTicket 回包：ticket/restriction 都是可选子消息，用 bHasXxx 表明服务端是否下发
struct FMatchTicketResult
{
    FMatchTicket Ticket;
    FMatchmakingRestriction Restriction;
    bool bHasTicket = false;
    bool bHasRestriction = false;
};

struct FMatchStatusResult
{
    FMatchTicket Ticket;
    FMatchFound Match;
    bool bHasTicket = false;
    bool bHasMatch = false;
};

struct FMatchAcceptResult
{
    FString RunID;
};

// 拉黑条目
struct FBlockEntry
{
    uint64 OwnerSteamID = 0;
    uint64 BlockedSteamID = 0;
    FString Reason;
    int64 CreatedAt = 0;
};
