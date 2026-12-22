#include "AntiCheatServiceImpl.h"
#include "AntiCheatManager.h"
#include "BehaviorAnalyzer.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

namespace
{
constexpr size_t kMaxIdLength = 96;

bool ValidateId(const std::string& value)
{
    return !value.empty() && value.size() <= kMaxIdLength;
}

bool IsAcceptedEvidence(uint32_t evidence_type)
{
    return evidence_type == EVIDENCE_DS_EVENT_STREAM || evidence_type == EVIDENCE_BATTLE_LOG;
}

void FillTicket(const ReportRecord& record, ::AntiCheatService::ReportTicket* target)
{
    target->set_ticket_id(record.ticket_id);
    target->set_reporter_id(record.reporter_id);
    target->set_suspect_id(record.suspect_id);
    target->set_violation_type(record.violation_type);
    target->set_reason(record.reason);
    target->set_run_id(record.run_id);
    target->set_status(record.status);
    target->set_created_at(record.created_at);
    target->set_updated_at(record.updated_at);
    for (const auto& evidence : record.evidence)
    {
        auto* ref = target->add_evidence();
        ref->set_evidence_id(evidence.evidence_id);
        ref->set_evidence_type(evidence.evidence_type);
        ref->set_storage_uri(evidence.storage_uri);
        ref->set_sha256(evidence.sha256);
        ref->set_captured_at(evidence.captured_at);
    }
}

bool ConvertEvidence(const google::protobuf::RepeatedPtrField<::AntiCheatService::ReportEvidenceRef>& inputs,
                     std::vector<ReportEvidenceInput>* outputs)
{
    if (inputs.empty())
    {
        return false;
    }
    for (const auto& input : inputs)
    {
        // 只收 DS 事件流与战斗日志，不收玩家录像
        if (!IsAcceptedEvidence(input.evidence_type()) || input.storage_uri().empty())
        {
            return false;
        }
        ReportEvidenceInput evidence;
        evidence.evidence_id = input.evidence_id();
        evidence.evidence_type = input.evidence_type();
        evidence.storage_uri = input.storage_uri();
        evidence.sha256 = input.sha256();
        evidence.captured_at = input.captured_at();
        outputs->push_back(evidence);
    }
    return true;
}
}

AntiCheatServiceImpl::AntiCheatServiceImpl(std::shared_ptr<IReportRepository> report_repository)
    : report_repository_(std::move(report_repository))
{
}

AntiCheatServiceImpl::~AntiCheatServiceImpl()
{
}

grpc::Status AntiCheatServiceImpl::ReportPlayerAction(
    grpc::ServerContext* context,
    const ::AntiCheatService::ReportPlayerActionRequest* request,
    ::AntiCheatService::ReportPlayerActionResponse* response)
{
    uint64_t steam_id = request->steam_id();
    const std::string& action_type = request->action_type();
    uint32_t value = request->value();

    LOG_INFO("ReportPlayerAction request: steam_id={}, action={}, value={}",
             steam_id, action_type, value);

    bool suspicious = BehaviorAnalyzer::Instance().AnalyzePlayerBehavior(steam_id, action_type, value);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_suspicious(suspicious);

    return grpc::Status::OK;
}

grpc::Status AntiCheatServiceImpl::CheckPlayerStatus(
    grpc::ServerContext* context,
    const ::AntiCheatService::CheckPlayerStatusRequest* request,
    ::AntiCheatService::CheckPlayerStatusResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("CheckPlayerStatus request: steam_id={}", steam_id);

    auto status = AntiCheatManager::Instance().GetPlayerStatus(steam_id);
    if (!status)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_steam_id(status->steam_id);
    response->set_is_suspicious(status->is_suspicious);
    response->set_violation_count(status->violation_count);
    response->set_banned(status->banned);

    return grpc::Status::OK;
}

grpc::Status AntiCheatServiceImpl::ReportCheater(
    grpc::ServerContext* context,
    const ::AntiCheatService::ReportCheaterRequest* request,
    ::AntiCheatService::ReportCheaterResponse* response)
{
    uint64_t reporter_id = request->reporter_id();
    uint64_t suspect_id = request->suspect_id();
    const std::string& reason = request->reason();

    LOG_INFO("ReportCheater request: reporter={}, suspect={}, reason={}",
             reporter_id, suspect_id, reason);

    auto violation_type = static_cast<ViolationType>(request->violation_type());

    if (AntiCheatManager::Instance().ReportViolation(suspect_id, violation_type, reason))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status AntiCheatServiceImpl::GetViolationRecords(
    grpc::ServerContext* context,
    const ::AntiCheatService::GetViolationRecordsRequest* request,
    ::AntiCheatService::GetViolationRecordsResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("GetViolationRecords request: steam_id={}", steam_id);

    auto records = AntiCheatManager::Instance().GetPlayerRecords(steam_id);

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& record : records)
    {
        auto* r = response->add_records();
        r->set_steam_id(record->steam_id);
        r->set_violation_type(static_cast<uint32_t>(record->type));
        r->set_severity(record->severity);
        r->set_evidence(record->evidence);
        r->set_confirmed(record->confirmed);
    }

    return grpc::Status::OK;
}
grpc::Status AntiCheatServiceImpl::SubmitReport(
    grpc::ServerContext* context,
    const ::AntiCheatService::SubmitReportRequest* request,
    ::AntiCheatService::SubmitReportResponse* response)
{
    (void)context;
    if (request->reporter_id() == 0 || request->suspect_id() == 0 ||
        request->reporter_id() == request->suspect_id() || !ValidateId(request->idempotency_key()) ||
        request->violation_type() < VIOLATION_CHEAT ||
        request->violation_type() > VIOLATION_MALICIOUS_PARTY)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    SubmitReportInput input;
    if (!ConvertEvidence(request->evidence(), &input.evidence))
    {
        response->set_error_code(ErrorCode::REPORT_EVIDENCE_INVALID);
        return grpc::Status::OK;
    }
    input.reporter_id = request->reporter_id();
    input.suspect_id = request->suspect_id();
    input.violation_type = request->violation_type();
    input.reason = request->reason();
    input.run_id = request->run_id();
    input.idempotency_key = request->idempotency_key();

    const SubmitReportResult result = report_repository_->SubmitReport(input);
    response->set_error_code(result.error_code);
    if (result.error_code == 0)
    {
        FillTicket(result.ticket, response->mutable_ticket());
    }

    LOG_INFO("SubmitReport: reporter={}, suspect={}, type={}, run={}, error={}, replayed={}, ticket={}",
             input.reporter_id, input.suspect_id, input.violation_type, input.run_id,
             result.error_code, result.replayed, result.ticket.ticket_id);
    return grpc::Status::OK;
}

grpc::Status AntiCheatServiceImpl::GetReportStatus(
    grpc::ServerContext* context,
    const ::AntiCheatService::GetReportStatusRequest* request,
    ::AntiCheatService::GetReportStatusResponse* response)
{
    (void)context;
    if (request->reporter_id() == 0 || !ValidateId(request->ticket_id()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const auto ticket = report_repository_->GetReport(request->ticket_id());
    if (!ticket)
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }
    if (ticket->reporter_id != request->reporter_id())
    {
        response->set_error_code(ErrorCode::INSUFFICIENT_PERMISSIONS);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    FillTicket(*ticket, response->mutable_ticket());
    LOG_INFO("GetReportStatus: reporter={}, ticket={}, status={}", request->reporter_id(),
             request->ticket_id(), ticket->status);
    return grpc::Status::OK;
}

grpc::Status AntiCheatServiceImpl::SubmitAppeal(
    grpc::ServerContext* context,
    const ::AntiCheatService::SubmitAppealRequest* request,
    ::AntiCheatService::SubmitAppealResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || !ValidateId(request->ticket_id()) ||
        !ValidateId(request->idempotency_key()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    AppealInput input;
    input.steam_id = request->steam_id();
    input.ticket_id = request->ticket_id();
    input.reason = request->reason();
    input.idempotency_key = request->idempotency_key();
    if (request->evidence_size() > 0 && !ConvertEvidence(request->evidence(), &input.evidence))
    {
        response->set_error_code(ErrorCode::REPORT_EVIDENCE_INVALID);
        return grpc::Status::OK;
    }

    const AppealResult result = report_repository_->SubmitAppeal(input);
    response->set_error_code(result.error_code);
    response->set_appeal_id(result.appeal_id);

    LOG_INFO("SubmitAppeal: steam_id={}, ticket={}, error={}, appeal_id={}", input.steam_id,
             input.ticket_id, result.error_code, result.appeal_id);
    return grpc::Status::OK;
}
