#include "InMemoryReportRepository.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"

#include <utility>

SubmitReportResult InMemoryReportRepository::SubmitReport(const SubmitReportInput& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    SubmitReportResult result;

    if (!request.idempotency_key.empty())
    {
        auto cached = idempotency_.find(request.idempotency_key);
        if (cached != idempotency_.end())
        {
            auto ticket = tickets_.find(cached->second);
            if (ticket != tickets_.end())
            {
                result.ticket = ticket->second;
                result.replayed = true;
                return result;
            }
        }
    }

    // 同局同人（run_id 非空）重复提交按幂等处理
    if (auto existing = FindDedupLocked(request))
    {
        if (!request.idempotency_key.empty())
        {
            idempotency_[request.idempotency_key] = existing->ticket_id;
        }
        result.ticket = *existing;
        result.replayed = true;
        return result;
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    const uint64_t sequence = ++sequence_;
    ReportRecord ticket;
    ticket.ticket_id = "rp-" + std::to_string(request.reporter_id) + "-" + std::to_string(now) + "-" +
                       std::to_string(sequence);
    ticket.report_id = MakeNumericReportId(now, sequence);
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
    for (size_t i = 0; i < ticket.evidence.size(); ++i)
    {
        if (ticket.evidence[i].evidence_id.empty())
        {
            ticket.evidence[i].evidence_id = ticket.ticket_id + "-ev" + std::to_string(i + 1);
        }
    }

    tickets_[ticket.ticket_id] = ticket;
    if (!request.idempotency_key.empty())
    {
        idempotency_[request.idempotency_key] = ticket.ticket_id;
    }

    result.ticket = ticket;
    return result;
}

std::optional<ReportRecord> InMemoryReportRepository::GetReport(const std::string& ticket_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = tickets_.find(ticket_id);
    if (it == tickets_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::optional<ReportRecord> InMemoryReportRepository::GetReportByNumericId(uint64_t report_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [id, ticket] : tickets_)
    {
        (void)id;
        if (ticket.report_id == report_id)
        {
            return ticket;
        }
    }
    return std::nullopt;
}

AppealResult InMemoryReportRepository::SubmitAppeal(const AppealInput& request)
{
    std::lock_guard<std::mutex> lock(mutex_);
    AppealResult result;

    auto it = tickets_.find(request.ticket_id);
    if (it == tickets_.end())
    {
        result.error_code = ErrorCode::RESOURCE_NOT_FOUND;
        return result;
    }

    ReportRecord& ticket = it->second;
    if (ticket.suspect_id != request.steam_id)
    {
        result.error_code = ErrorCode::INSUFFICIENT_PERMISSIONS;
        return result;
    }
    if (!ticket.appeal_id.empty())
    {
        result.error_code = ErrorCode::APPEAL_ALREADY_SUBMITTED;
        return result;
    }
    if (ticket.status != REPORT_STATUS_CONFIRMED)
    {
        // 只有被处罚（已确认）的工单才可申诉
        result.error_code = ErrorCode::INVALID_REQUEST;
        return result;
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    if (now > ticket.updated_at + APPEAL_WINDOW_SECONDS)
    {
        result.error_code = ErrorCode::APPEAL_WINDOW_CLOSED;
        return result;
    }

    ticket.appeal_id = "ap-" + ticket.ticket_id + "-" + std::to_string(now);
    ticket.appeal_reason = request.reason;
    ticket.appeal_status = REPORT_STATUS_PENDING;
    ticket.appealed_at = now;
    ticket.updated_at = now;
    // 申诉受理后工单进入 APPEALING，等待管理面裁决
    ticket.status = REPORT_STATUS_APPEALING;

    result.appeal_id = ticket.appeal_id;
    return result;
}

void InMemoryReportRepository::SetStatus(const std::string& ticket_id, uint32_t status)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = tickets_.find(ticket_id);
    if (it == tickets_.end())
    {
        return;
    }
    it->second.status = status;
    it->second.updated_at = static_cast<uint64_t>(GetCurrentTimestamp());
    // 仅确认的挂机/掉线滥用自动施加匹配冷却；作弊与辱骂转人工/Steam
    if (status == REPORT_STATUS_CONFIRMED && it->second.violation_type == VIOLATION_IDLE_GRIEF)
    {
        it->second.punishment_type = PUNISHMENT_MATCHMAKING_COOLDOWN;
        it->second.punishment_until = it->second.updated_at + 3600;
    }
}

IReportRepository::StatusCasResult InMemoryReportRepository::CompareAndSetStatus(
    const std::string& ticket_id, uint32_t expected_status, uint32_t new_status, uint64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);
    StatusCasResult result;
    auto it = tickets_.find(ticket_id);
    if (it == tickets_.end())
    {
        return result;
    }
    result.found = true;
    result.status = it->second.status;
    result.updated_at = it->second.updated_at;
    if (expected_status != 0 && it->second.status != expected_status)
    {
        return result;
    }
    it->second.status = new_status;
    it->second.updated_at = now;
    result.matched = true;
    result.status = new_status;
    result.updated_at = now;
    return result;
}

std::optional<ReportRecord> InMemoryReportRepository::FindDedupLocked(
    const SubmitReportInput& request) const
{
    if (request.run_id.empty())
    {
        return std::nullopt;
    }
    for (const auto& [id, ticket] : tickets_)
    {
        (void)id;
        if (ticket.reporter_id == request.reporter_id && ticket.suspect_id == request.suspect_id &&
            ticket.run_id == request.run_id)
        {
            return ticket;
        }
    }
    return std::nullopt;
}
