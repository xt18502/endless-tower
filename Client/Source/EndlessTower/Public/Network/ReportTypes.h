#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// 举报 / 申诉的客户端数据结构（8008）。
// 取值与 Server/Common/proto/anti_cheat.proto、Server/Services/AntiCheat/include/ReportTypes.h
// 对齐，客户端不改写服务端语义。
// ---------------------------------------------------------------------------

// 受理四类：作弊/外挂、恶意挂机与破坏、辱骂骚扰、恶意组队
enum class EViolationType : uint8
{
    Cheat = 1,
    IdleGrief = 2,
    Abuse = 3,
    MaliciousParty = 4,
};

// 证据只收 DS 事件流与战斗日志；玩家录像（3）服务端明确拒收，客户端也不发
enum class EReportEvidenceType : uint8
{
    DSEventStream = 1,
    BattleLog = 2,
    PlayerVideo = 3,
};

enum class EReportTicketStatus : uint8
{
    Pending = 0,
    Reviewing = 1,
    Confirmed = 2,
    Rejected = 3,
    Appealing = 4,
    Upheld = 5,
    Overturned = 6,
    Closed = 7,
};

struct FReportEvidence
{
    FString EvidenceID;
    EReportEvidenceType EvidenceType = EReportEvidenceType::DSEventStream;
    FString StorageURI;
    FString SHA256;
    int64 CapturedAt = 0;
};

struct FReportTicket
{
    FString TicketID;
    uint64 ReporterID = 0;
    uint64 SuspectID = 0;
    EViolationType ViolationType = EViolationType::Cheat;
    FString Reason;
    FString RunID;
    EReportTicketStatus Status = EReportTicketStatus::Pending;
    TArray<FReportEvidence> Evidence;
    int64 CreatedAt = 0;
    int64 UpdatedAt = 0;
};

// 提交举报。RunID 为空表示不带对局信息（服务端按无 run 去重处理）
struct FReportSubmitRequest
{
    uint64 ReporterID = 0;
    uint64 SuspectID = 0;
    EViolationType ViolationType = EViolationType::Cheat;
    FString Reason;
    FString RunID;
    TArray<FReportEvidence> Evidence;
};

struct FReportSubmitResult
{
    FReportTicket Ticket;
    // proto3 里 ticket 是可选的，服务端只回 error_code 时这里为 false，避免把默认值当真实工单
    bool bHasTicket = false;
};

struct FAppealRequest
{
    uint64 SteamID = 0;
    FString TicketID;
    FString Reason;
    TArray<FReportEvidence> Evidence;
};

struct FAppealResult
{
    FString AppealID;
};
