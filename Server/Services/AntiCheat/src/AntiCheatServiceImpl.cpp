#include "AntiCheatServiceImpl.h"
#include "AntiCheatManager.h"
#include "BehaviorAnalyzer.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

AntiCheatServiceImpl::AntiCheatServiceImpl()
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
    (void)request;
    (void)response;
    // TODO(V2 举报提交)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("AntiCheatService.SubmitReport is registered but not implemented yet (V2 举报提交)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: AntiCheatService.SubmitReport");
}

grpc::Status AntiCheatServiceImpl::GetReportStatus(
    grpc::ServerContext* context,
    const ::AntiCheatService::GetReportStatusRequest* request,
    ::AntiCheatService::GetReportStatusResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 举报状态)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("AntiCheatService.GetReportStatus is registered but not implemented yet (V2 举报状态)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: AntiCheatService.GetReportStatus");
}

grpc::Status AntiCheatServiceImpl::SubmitAppeal(
    grpc::ServerContext* context,
    const ::AntiCheatService::SubmitAppealRequest* request,
    ::AntiCheatService::SubmitAppealResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 申诉提交)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("AntiCheatService.SubmitAppeal is registered but not implemented yet (V2 申诉提交)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: AntiCheatService.SubmitAppeal");
}
