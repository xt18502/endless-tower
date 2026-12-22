#include "MySqlReportRepository.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <atomic>
#include <memory>
#include <string>

namespace
{
constexpr const char* kTicketColumns =
    "ticket_id, reporter_id, suspect_id, violation_type, reason, run_id, status, created_at, "
    "updated_at, respond_deadline, punishment_type, punishment_until, appeal_id, appeal_reason, "
    "appeal_status, appealed_at, report_id";

std::string Escape(DBConnection* conn, const std::string& value)
{
    return "'" + conn->EscapeString(value) + "'";
}

uint64_t ToU64(const char* value)
{
    return value != nullptr ? std::stoull(value) : 0;
}

uint32_t ToU32(const char* value)
{
    return value != nullptr ? static_cast<uint32_t>(std::stoul(value)) : 0;
}

std::atomic<uint64_t> g_sequence{1};

std::string MakeTicketId(uint64_t reporter_id, uint64_t now)
{
    return "rp-" + std::to_string(reporter_id) + "-" + std::to_string(now) + "-" +
           std::to_string(g_sequence.fetch_add(1));
}

ReportRecord ReadTicket(MYSQL_ROW row)
{
    ReportRecord ticket;
    ticket.ticket_id = row[0] ? row[0] : "";
    ticket.reporter_id = ToU64(row[1]);
    ticket.suspect_id = ToU64(row[2]);
    ticket.violation_type = ToU32(row[3]);
    ticket.reason = row[4] ? row[4] : "";
    ticket.run_id = row[5] ? row[5] : "";
    ticket.status = ToU32(row[6]);
    ticket.created_at = ToU64(row[7]);
    ticket.updated_at = ToU64(row[8]);
    ticket.respond_deadline = ToU64(row[9]);
    ticket.punishment_type = ToU32(row[10]);
    ticket.punishment_until = ToU64(row[11]);
    ticket.appeal_id = row[12] ? row[12] : "";
    ticket.appeal_reason = row[13] ? row[13] : "";
    ticket.appeal_status = ToU32(row[14]);
    ticket.appealed_at = ToU64(row[15]);
    ticket.report_id = ToU64(row[16]);
    return ticket;
}

void LoadEvidence(DBConnection* conn, ReportRecord& ticket)
{
    const std::string sql =
        "SELECT evidence_id, evidence_type, storage_uri, sha256, captured_at FROM report_evidence "
        "WHERE ticket_id = " +
        Escape(conn, ticket.ticket_id) + " ORDER BY evidence_id";
    if (!conn->Query(sql))
    {
        return;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return;
    }
    MYSQL_ROW row = nullptr;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        ReportEvidenceInput evidence;
        evidence.evidence_id = row[0] ? row[0] : "";
        evidence.evidence_type = ToU32(row[1]);
        evidence.storage_uri = row[2] ? row[2] : "";
        evidence.sha256 = row[3] ? row[3] : "";
        evidence.captured_at = ToU64(row[4]);
        ticket.evidence.push_back(evidence);
    }
    mysql_free_result(result);
}

std::optional<ReportRecord> LoadTicket(DBConnection* conn, const std::string& ticket_id)
{
    const std::string sql = std::string("SELECT ") + kTicketColumns +
                            " FROM report_ticket WHERE ticket_id = " + Escape(conn, ticket_id);
    if (!conn->Query(sql))
    {
        return std::nullopt;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return std::nullopt;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    if (row == nullptr)
    {
        mysql_free_result(result);
        return std::nullopt;
    }
    ReportRecord ticket = ReadTicket(row);
    mysql_free_result(result);
    LoadEvidence(conn, ticket);
    return ticket;
}

std::string QueryTicketId(DBConnection* conn, const std::string& where)
{
    const std::string sql = "SELECT ticket_id FROM report_ticket WHERE " + where + " LIMIT 1";
    if (!conn->Query(sql))
    {
        return "";
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return "";
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    std::string ticket_id = row != nullptr && row[0] != nullptr ? row[0] : "";
    mysql_free_result(result);
    return ticket_id;
}

// 举报受理幂等：先按幂等键匹配（重复请求重放），再按“同局同举报人同被举报人”收敛，
// 保证同一局内对同一玩家只生成一张工单。
std::string FindExistingTicketId(DBConnection* conn, const SubmitReportInput& request)
{
    if (!request.idempotency_key.empty())
    {
        const std::string by_key =
            QueryTicketId(conn, "idempotency_key = " + Escape(conn, request.idempotency_key));
        if (!by_key.empty())
        {
            return by_key;
        }
    }

    if (!request.run_id.empty())
    {
        return QueryTicketId(conn, "reporter_id = " + std::to_string(request.reporter_id) +
                                       " AND suspect_id = " + std::to_string(request.suspect_id) +
                                       " AND run_id = " + Escape(conn, request.run_id));
    }

    return "";
}
}

SubmitReportResult MySqlReportRepository::SubmitReport(const SubmitReportInput& request)
{
    SubmitReportResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const std::string existing = FindExistingTicketId(conn.get(), request);
    if (!existing.empty())
    {
        auto ticket = LoadTicket(conn.get(), existing);
        if (ticket)
        {
            conn->Execute("COMMIT");
            result.ticket = *ticket;
            result.replayed = true;
            return result;
        }
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    ReportRecord ticket;
    ticket.ticket_id = MakeTicketId(request.reporter_id, now);
    ticket.report_id = MakeNumericReportId(now, g_sequence.load());
    ticket.reporter_id = request.reporter_id;
    ticket.suspect_id = request.suspect_id;
    ticket.violation_type = request.violation_type;
    ticket.reason = request.reason;
    ticket.run_id = request.run_id;
    ticket.status = REPORT_STATUS_PENDING;
    ticket.created_at = now;
    ticket.updated_at = now;
    ticket.respond_deadline = now + REPORT_RESPOND_WINDOW_SECONDS;
    ticket.evidence = request.evidence;

    // 空 run_id 统一写 NULL：唯一索引对 NULL 自动放行，非对局举报不参与同局去重。
    const std::string run_id_value =
        request.run_id.empty() ? std::string("NULL") : Escape(conn.get(), request.run_id);

    const std::string insert_ticket =
        "INSERT INTO report_ticket (ticket_id, reporter_id, suspect_id, violation_type, reason, "
        "run_id, status, idempotency_key, created_at, updated_at, respond_deadline, report_id) "
        "VALUES (" +
        Escape(conn.get(), ticket.ticket_id) + ", " + std::to_string(ticket.reporter_id) + ", " +
        std::to_string(ticket.suspect_id) + ", " + std::to_string(ticket.violation_type) + ", " +
        Escape(conn.get(), ticket.reason) + ", " + run_id_value + ", " +
        std::to_string(ticket.status) + ", " + Escape(conn.get(), request.idempotency_key) + ", " +
        std::to_string(ticket.created_at) + ", " + std::to_string(ticket.updated_at) + ", " +
        std::to_string(ticket.respond_deadline) + ", " + std::to_string(ticket.report_id) + ")";
    if (!conn->Execute(insert_ticket))
    {
        const uint32_t error_no = conn->GetErrorNo();
        conn->Execute("ROLLBACK");

        // 并发提交撞上唯一键（uk_report_run / uk_report_idem）：收敛到已落库的工单，
        // 不再把重复提交当失败返回。
        if (error_no == 1062)
        {
            std::string existing_id;
            if (!request.idempotency_key.empty())
            {
                existing_id = QueryTicketId(
                    conn.get(), "idempotency_key = " + Escape(conn.get(), request.idempotency_key));
            }
            if (existing_id.empty())
            {
                // 空 run_id 落库为 NULL，回查时不能用 = 匹配
                const std::string run_condition =
                    request.run_id.empty()
                        ? std::string(" AND run_id IS NULL")
                        : " AND run_id = " + Escape(conn.get(), request.run_id);
                existing_id = QueryTicketId(
                    conn.get(), "reporter_id = " + std::to_string(request.reporter_id) +
                                    " AND suspect_id = " + std::to_string(request.suspect_id) +
                                    run_condition);
            }
            if (!existing_id.empty())
            {
                auto existing_ticket = LoadTicket(conn.get(), existing_id);
                if (existing_ticket)
                {
                    result.ticket = *existing_ticket;
                    result.replayed = true;
                    return result;
                }
            }
        }

        LOG_ERROR("SubmitReport insert failed: {}", error_no);
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    for (size_t i = 0; i < ticket.evidence.size(); ++i)
    {
        if (ticket.evidence[i].evidence_id.empty())
        {
            ticket.evidence[i].evidence_id = ticket.ticket_id + "-ev" + std::to_string(i + 1);
        }
        const std::string insert_evidence =
            "INSERT INTO report_evidence (evidence_id, ticket_id, evidence_type, storage_uri, "
            "sha256, captured_at, created_at) VALUES (" +
            Escape(conn.get(), ticket.evidence[i].evidence_id) + ", " +
            Escape(conn.get(), ticket.ticket_id) + ", " +
            std::to_string(ticket.evidence[i].evidence_type) + ", " +
            Escape(conn.get(), ticket.evidence[i].storage_uri) + ", " +
            Escape(conn.get(), ticket.evidence[i].sha256) + ", " +
            std::to_string(ticket.evidence[i].captured_at) + ", " + std::to_string(now) + ")";
        if (!conn->Execute(insert_evidence))
        {
            conn->Execute("ROLLBACK");
            result.error_code = ErrorCode::DATABASE_ERROR;
            return result;
        }
    }

    if (!conn->Execute("COMMIT"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.ticket = ticket;
    return result;
}

std::optional<ReportRecord> MySqlReportRepository::GetReport(const std::string& ticket_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return std::nullopt;
    }
    return LoadTicket(conn.get(), ticket_id);
}

std::optional<ReportRecord> MySqlReportRepository::GetReportByNumericId(uint64_t report_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return std::nullopt;
    }
    const std::string sql = std::string("SELECT ") + kTicketColumns +
                            " FROM report_ticket WHERE report_id = " + std::to_string(report_id);
    if (!conn->Query(sql))
    {
        return std::nullopt;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return std::nullopt;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    if (row == nullptr)
    {
        mysql_free_result(result);
        return std::nullopt;
    }
    ReportRecord ticket = ReadTicket(row);
    mysql_free_result(result);
    LoadEvidence(conn.get(), ticket);
    return ticket;
}

AppealResult MySqlReportRepository::SubmitAppeal(const AppealInput& request)
{
    AppealResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    const std::string select_sql =
        "SELECT suspect_id, appeal_id, updated_at, status FROM report_ticket WHERE ticket_id = " +
        Escape(conn.get(), request.ticket_id) + " FOR UPDATE";
    if (!conn->Query(select_sql))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_RES* select_result = conn->GetResult();
    if (select_result == nullptr)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }
    MYSQL_ROW row = mysql_fetch_row(select_result);
    if (row == nullptr)
    {
        mysql_free_result(select_result);
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }
    const uint64_t suspect_id = ToU64(row[0]);
    const std::string existing_appeal = row[1] ? row[1] : "";
    const uint64_t updated_at = ToU64(row[2]);
    const uint32_t status = ToU32(row[3]);
    mysql_free_result(select_result);

    if (suspect_id != request.steam_id)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::INSUFFICIENT_PERMISSIONS;
        return result;
    }
    if (!existing_appeal.empty())
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::APPEAL_ALREADY_SUBMITTED;
        return result;
    }
    if (status != REPORT_STATUS_CONFIRMED)
    {
        // 只有被处罚（已确认）的工单才可申诉
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::INVALID_REQUEST;
        return result;
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    if (now > updated_at + APPEAL_WINDOW_SECONDS)
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::APPEAL_WINDOW_CLOSED;
        return result;
    }

    const std::string appeal_id = "ap-" + request.ticket_id + "-" + std::to_string(now);
    const std::string update_sql =
        "UPDATE report_ticket SET appeal_id = " + Escape(conn.get(), appeal_id) +
        ", appeal_reason = " + Escape(conn.get(), request.reason) + ", appeal_status = " +
        std::to_string(REPORT_STATUS_PENDING) + ", appealed_at = " + std::to_string(now) +
        ", status = " + std::to_string(REPORT_STATUS_APPEALING) + ", updated_at = " +
        std::to_string(now) + " WHERE ticket_id = " + Escape(conn.get(), request.ticket_id);
    if (!conn->Execute(update_sql) || !conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        result.error_code = ErrorCode::DATABASE_ERROR;
        return result;
    }

    result.appeal_id = appeal_id;
    return result;
}

void MySqlReportRepository::SetStatus(const std::string& ticket_id, uint32_t status)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return;
    }
    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    std::string update_sql = "UPDATE report_ticket SET status = " + std::to_string(status) +
                             ", updated_at = " + std::to_string(now);
    if (status == REPORT_STATUS_CONFIRMED)
    {
        // 仅确认的挂机/掉线滥用自动施加匹配冷却
        update_sql +=
            ", punishment_type = IF(violation_type = " + std::to_string(VIOLATION_IDLE_GRIEF) +
            ", " + std::to_string(PUNISHMENT_MATCHMAKING_COOLDOWN) + ", punishment_type)" +
            ", punishment_until = IF(violation_type = " + std::to_string(VIOLATION_IDLE_GRIEF) +
            ", " + std::to_string(now + 3600) + ", punishment_until)";
    }
    update_sql += " WHERE ticket_id = " + Escape(conn.get(), ticket_id);
    if (!conn->Execute(update_sql))
    {
        LOG_ERROR("SetStatus failed: ticket={}, error={}", ticket_id, conn->GetErrorNo());
    }
}

IReportRepository::StatusCasResult MySqlReportRepository::CompareAndSetStatus(
    const std::string& ticket_id, uint32_t expected_status, uint32_t new_status, uint64_t now)
{
    StatusCasResult result;
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return result;
    }

    const std::string select_sql = "SELECT status, updated_at FROM report_ticket WHERE ticket_id = " +
                                   Escape(conn.get(), ticket_id);
    if (!conn->Query(select_sql))
    {
        return result;
    }
    MYSQL_RES* select_result = conn->GetResult();
    if (select_result == nullptr)
    {
        return result;
    }
    MYSQL_ROW row = mysql_fetch_row(select_result);
    if (row == nullptr)
    {
        mysql_free_result(select_result);
        return result;
    }
    result.found = true;
    result.status = ToU32(row[0]);
    result.updated_at = ToU64(row[1]);
    mysql_free_result(select_result);

    if (expected_status != 0 && result.status != expected_status)
    {
        return result;
    }

    std::string update_sql = "UPDATE report_ticket SET status = " + std::to_string(new_status) +
                             ", updated_at = " + std::to_string(now) + " WHERE ticket_id = " +
                             Escape(conn.get(), ticket_id);
    if (expected_status != 0)
    {
        update_sql += " AND status = " + std::to_string(expected_status);
    }
    if (!conn->Execute(update_sql) || conn->GetAffectedRows() == 0)
    {
        return result;
    }

    result.matched = true;
    result.status = new_status;
    result.updated_at = now;
    return result;
}
