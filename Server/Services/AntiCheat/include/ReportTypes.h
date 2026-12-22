#pragma once

#include <cstdint>
#include <string>
#include <vector>

// 8008 举报 / 申诉领域模型（契约见 Common/proto/anti_cheat.proto）
//
// 业务口径：
// - 受理四类：1=作弊 2=恶意挂机与破坏 3=辱骂骚扰 4=恶意组队；
// - 证据只收 DS 事件流与战斗日志（evidence_type 1/2），不收玩家录像（3）；
// - 举报 1 次/局/人，同局同人重复提交按幂等处理；
// - 受理反馈窗口 72 小时，申诉窗口 7 天；
// - 自动处罚只覆盖确认的挂机与掉线滥用（施加临时匹配冷却），作弊/辱骂转人工或 Steam。

inline constexpr uint32_t REPORT_STATUS_PENDING = 0;
inline constexpr uint32_t REPORT_STATUS_REVIEWING = 1;
inline constexpr uint32_t REPORT_STATUS_CONFIRMED = 2;
inline constexpr uint32_t REPORT_STATUS_REJECTED = 3;
// 管理面状态机扩展（与 proto ReportTicketStatus 1:1 映射，见 AdminTypes.h）
inline constexpr uint32_t REPORT_STATUS_APPEALING = 4;
inline constexpr uint32_t REPORT_STATUS_UPHELD = 5;
inline constexpr uint32_t REPORT_STATUS_OVERTURNED = 6;
inline constexpr uint32_t REPORT_STATUS_CLOSED = 7;

inline constexpr uint32_t VIOLATION_CHEAT = 1;
inline constexpr uint32_t VIOLATION_IDLE_GRIEF = 2;
inline constexpr uint32_t VIOLATION_ABUSE = 3;
inline constexpr uint32_t VIOLATION_MALICIOUS_PARTY = 4;

inline constexpr uint32_t EVIDENCE_DS_EVENT_STREAM = 1;
inline constexpr uint32_t EVIDENCE_BATTLE_LOG = 2;
inline constexpr uint32_t EVIDENCE_PLAYER_VIDEO = 3;  // 不接受

inline constexpr uint64_t REPORT_RESPOND_WINDOW_SECONDS = 72ULL * 3600ULL;
inline constexpr uint64_t APPEAL_WINDOW_SECONDS = 7ULL * 86400ULL;

// 管理面数字工单号：时间戳(秒) * 1e6 + 进程内序号
inline uint64_t MakeNumericReportId(uint64_t now, uint64_t sequence)
{
    return now * 1000000ULL + (sequence % 1000000ULL);
}

// 自动处罚类型（当前只有匹配冷却）
inline constexpr uint32_t PUNISHMENT_NONE = 0;
inline constexpr uint32_t PUNISHMENT_MATCHMAKING_COOLDOWN = 1;

struct ReportEvidenceInput
{
    std::string evidence_id;
    uint32_t evidence_type = 0;
    std::string storage_uri;
    std::string sha256;
    uint64_t captured_at = 0;
};

struct ReportRecord
{
    std::string ticket_id;
    // 管理面使用的外部数字 ID（proto report_id）；与 ticket_id 一一对应
    uint64_t report_id = 0;
    uint64_t reporter_id = 0;
    uint64_t suspect_id = 0;
    uint32_t violation_type = 0;
    std::string reason;
    std::string run_id;
    uint32_t status = REPORT_STATUS_PENDING;
    std::vector<ReportEvidenceInput> evidence;
    uint64_t created_at = 0;
    uint64_t updated_at = 0;
    uint64_t respond_deadline = 0;
    uint32_t punishment_type = PUNISHMENT_NONE;
    uint64_t punishment_until = 0;
    std::string appeal_id;
    std::string appeal_reason;
    uint32_t appeal_status = 0;
    uint64_t appealed_at = 0;
};

struct SubmitReportInput
{
    uint64_t reporter_id = 0;
    uint64_t suspect_id = 0;
    uint32_t violation_type = 0;
    std::string reason;
    std::string run_id;
    std::vector<ReportEvidenceInput> evidence;
    std::string idempotency_key;
};

struct SubmitReportResult
{
    int32_t error_code = 0;
    ReportRecord ticket;
    bool replayed = false;
};

struct AppealInput
{
    uint64_t steam_id = 0;
    std::string ticket_id;
    std::string reason;
    std::vector<ReportEvidenceInput> evidence;
    std::string idempotency_key;
};

struct AppealResult
{
    int32_t error_code = 0;
    std::string appeal_id;
};
