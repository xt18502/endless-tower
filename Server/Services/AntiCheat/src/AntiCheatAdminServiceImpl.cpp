#include "AntiCheatAdminServiceImpl.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <utility>

namespace
{
constexpr size_t kMaxIdLength = 64;
constexpr size_t kMaxReasonLength = 512;

std::atomic<uint64_t> g_punishment_sequence{1};

bool ValidText(const std::string& value, size_t max_length)
{
    return !value.empty() && value.size() <= max_length;
}

std::string ToJson(const ::AntiCheatService::UpdateReportTicketStatusResponse& response,
                   bool replayed)
{
    nlohmann::json blob;
    blob["error_code"] = response.error_code();
    blob["report_id"] = response.report_id();
    blob["status"] = response.status();
    blob["updated_at"] = response.updated_at();
    blob["replayed"] = replayed;
    return blob.dump();
}

std::string ToJson(const ::AntiCheatService::ApplyPunishmentResponse& response)
{
    nlohmann::json blob;
    blob["error_code"] = response.error_code();
    blob["punishment_id"] = response.punishment_id();
    blob["target_steam_id"] = response.target_steam_id();
    blob["punishment_type"] = response.punishment_type();
    blob["expires_at"] = response.expires_at();
    blob["appeal_deadline"] = response.appeal_deadline();
    return blob.dump();
}

bool FromJson(const std::string& text,
              ::AntiCheatService::UpdateReportTicketStatusResponse* response)
{
    try
    {
        const auto blob = nlohmann::json::parse(text);
        response->set_error_code(blob.value("error_code", 0));
        response->set_report_id(blob.value("report_id", 0ULL));
        response->set_status(static_cast<::AntiCheatService::ReportTicketStatus>(
            blob.value("status", 0U)));
        response->set_updated_at(blob.value("updated_at", 0ULL));
        response->set_replayed(true);
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

bool FromJson(const std::string& text, ::AntiCheatService::ApplyPunishmentResponse* response)
{
    try
    {
        const auto blob = nlohmann::json::parse(text);
        response->set_error_code(blob.value("error_code", 0));
        response->set_punishment_id(blob.value("punishment_id", 0ULL));
        response->set_target_steam_id(blob.value("target_steam_id", 0ULL));
        response->set_punishment_type(static_cast<::AntiCheatService::PunishmentType>(
            blob.value("punishment_type", 0U)));
        response->set_expires_at(blob.value("expires_at", 0ULL));
        response->set_appeal_deadline(blob.value("appeal_deadline", 0ULL));
        response->set_replayed(true);
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}
}

AntiCheatAdminServiceImpl::AntiCheatAdminServiceImpl(
    std::shared_ptr<IReportRepository> report_repository,
    std::shared_ptr<IAdminRepository> admin_repository, AdminAuthGuard guard, AdminLimits limits)
    : report_repository_(std::move(report_repository)),
      admin_repository_(std::move(admin_repository)),
      guard_(std::move(guard)),
      limits_(limits)
{
}

int32_t AntiCheatAdminServiceImpl::CheckIdempotency(const std::string& account,
                                                    const std::string& key,
                                                    const std::string& request_hash,
                                                    std::string* response_blob)
{
    const auto record = admin_repository_->FindIdempotency(account, key);
    if (!record)
    {
        return 0;
    }
    if (record->request_hash != request_hash)
    {
        return ErrorCode::IDEMPOTENCY_CONFLICT;
    }
    *response_blob = record->response_blob;
    return 1;
}

grpc::Status AntiCheatAdminServiceImpl::UpdateReportTicketStatus(
    grpc::ServerContext* context,
    const ::AntiCheatService::UpdateReportTicketStatusRequest* request,
    ::AntiCheatService::UpdateReportTicketStatusResponse* response)
{
    const int32_t auth = guard_.Authorize(context);
    if (auth != 0)
    {
        LOG_WARN("Admin UpdateReportTicketStatus rejected: auth={}", auth);
        response->set_error_code(auth);
        return grpc::Status::OK;
    }

    const uint32_t new_db_status = ToDbStatus(request->new_status());
    const uint32_t expected_db_status = request->expected_status() == 0
                                            ? 0
                                            : ToDbStatus(request->expected_status());
    if (request->report_id() == 0 || new_db_status == 0xFFFFFFFFu ||
        expected_db_status == 0xFFFFFFFFu || !ValidText(request->operator_id(), kMaxIdLength) ||
        !ValidText(request->reason(), kMaxReasonLength) ||
        !ValidText(request->idempotency_key(), kMaxIdLength))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const std::string canonical =
        "UpdateReportTicketStatus|" + std::to_string(request->report_id()) + "|" +
        std::to_string(request->new_status()) + "|" + std::to_string(request->expected_status()) +
        "|" + request->operator_id() + "|" + request->reason() + "|" +
        request->idempotency_key();
    const std::string request_hash = AdminRequestHash(canonical);

    std::string replayed_blob;
    const int32_t idem = CheckIdempotency(request->operator_id(), request->idempotency_key(),
                                          request_hash, &replayed_blob);
    if (idem == ErrorCode::IDEMPOTENCY_CONFLICT)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_CONFLICT);
        return grpc::Status::OK;
    }
    if (idem == 1)
    {
        if (!FromJson(replayed_blob, response))
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
        }
        return grpc::Status::OK;
    }

    const auto ticket = report_repository_->GetReportByNumericId(request->report_id());
    if (!ticket)
    {
        response->set_error_code(ErrorCode::TICKET_NOT_FOUND);
        return grpc::Status::OK;
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    const uint32_t current_proto = ToProtoStatus(ticket->status);
    if (request->expected_status() != 0 && request->expected_status() != current_proto)
    {
        LOG_WARN("Admin status CAS failed: report={} expected={} current={}", request->report_id(),
                 static_cast<int32_t>(request->expected_status()), current_proto);
        response->set_error_code(ErrorCode::TICKET_STATE_CONFLICT);
        return grpc::Status::OK;
    }

    if (request->new_status() == current_proto)
    {
        // 已处于目标状态：幂等成功，不重复写库
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_report_id(ticket->report_id);
        response->set_status(request->new_status());
        response->set_updated_at(ticket->updated_at);
        response->set_replayed(true);
        return grpc::Status::OK;
    }

    if (!IsAllowedStatusTransition(ticket->status, new_db_status))
    {
        LOG_WARN("Admin illegal transition: report={} {} -> {}", request->report_id(),
                 ticket->status, new_db_status);
        response->set_error_code(ErrorCode::TICKET_STATE_CONFLICT);
        return grpc::Status::OK;
    }

    const auto cas = report_repository_->CompareAndSetStatus(ticket->ticket_id, ticket->status,
                                                             new_db_status, now);
    if (!cas.matched)
    {
        response->set_error_code(ErrorCode::TICKET_STATE_CONFLICT);
        return grpc::Status::OK;
    }

    // OVERTURNED 必须联动撤销处罚
    if (new_db_status == REPORT_STATUS_OVERTURNED)
    {
        admin_repository_->RevokePunishments(ticket->suspect_id);
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_report_id(ticket->report_id);
    response->set_status(request->new_status());
    response->set_updated_at(cas.updated_at);
    response->set_replayed(false);

    const uint64_t expires_at =
        now + static_cast<uint64_t>(limits_.idempotency_ttl_days) * 86400ULL;
    admin_repository_->SaveIdempotency(request->operator_id(), request->idempotency_key(),
                                       "UpdateReportTicketStatus", request_hash, ToJson(*response, false),
                                       now, expires_at);

    LOG_INFO("Admin UpdateReportTicketStatus: report={} status={} operator={} error=0",
             request->report_id(), static_cast<int32_t>(request->new_status()),
             request->operator_id());
    return grpc::Status::OK;
}

grpc::Status AntiCheatAdminServiceImpl::ApplyPunishment(
    grpc::ServerContext* context,
    const ::AntiCheatService::ApplyPunishmentRequest* request,
    ::AntiCheatService::ApplyPunishmentResponse* response)
{
    const int32_t auth = guard_.Authorize(context);
    if (auth != 0)
    {
        LOG_WARN("Admin ApplyPunishment rejected: auth={}", auth);
        response->set_error_code(auth);
        return grpc::Status::OK;
    }

    const uint32_t punishment_type = request->punishment_type();
    const bool valid_type = punishment_type == ADMIN_PUNISHMENT_WARNING ||
                            punishment_type == ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN ||
                            punishment_type == ADMIN_PUNISHMENT_ACCOUNT_BAN;
    bool duration_valid = true;
    if (punishment_type == ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN)
    {
        duration_valid = request->duration_seconds() > 0 &&
                         request->duration_seconds() <= limits_.cooldown_max_seconds;
    }
    else if (punishment_type == ADMIN_PUNISHMENT_WARNING)
    {
        duration_valid = true;  // 警告忽略时长
    }

    if (request->target_steam_id() == 0 || !valid_type || !duration_valid ||
        !ValidText(request->reason(), kMaxReasonLength) ||
        !ValidText(request->operator_id(), kMaxIdLength) ||
        !ValidText(request->idempotency_key(), kMaxIdLength))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const std::string canonical =
        "ApplyPunishment|" + std::to_string(request->target_steam_id()) + "|" +
        std::to_string(punishment_type) + "|" + request->reason() + "|" +
        std::to_string(request->source_report_id()) + "|" +
        std::to_string(request->duration_seconds()) + "|" + request->operator_id() + "|" +
        request->idempotency_key();
    const std::string request_hash = AdminRequestHash(canonical);

    std::string replayed_blob;
    const int32_t idem = CheckIdempotency(request->operator_id(), request->idempotency_key(),
                                          request_hash, &replayed_blob);
    if (idem == ErrorCode::IDEMPOTENCY_CONFLICT)
    {
        response->set_error_code(ErrorCode::IDEMPOTENCY_CONFLICT);
        return grpc::Status::OK;
    }
    if (idem == 1)
    {
        if (!FromJson(replayed_blob, response))
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
        }
        return grpc::Status::OK;
    }

    if (request->source_report_id() != 0)
    {
        const auto ticket = report_repository_->GetReportByNumericId(request->source_report_id());
        if (!ticket || ticket->suspect_id != request->target_steam_id())
        {
            response->set_error_code(ErrorCode::TICKET_NOT_FOUND);
            return grpc::Status::OK;
        }
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    if (!admin_repository_->IsKnownTarget(request->target_steam_id()))
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    if (admin_repository_->HasActivePunishment(request->target_steam_id(), punishment_type, now))
    {
        response->set_error_code(ErrorCode::PUNISHMENT_CONFLICT);
        return grpc::Status::OK;
    }

    IAdminRepository::PunishmentRecord record;
    record.steam_id = request->target_steam_id();
    record.punishment_type = punishment_type;
    record.start_at = now;
    record.reason = request->reason();
    if (punishment_type == ADMIN_PUNISHMENT_MATCHMAKING_COOLDOWN)
    {
        record.expires_at = now + request->duration_seconds();
    }
    else if (punishment_type == ADMIN_PUNISHMENT_ACCOUNT_BAN && request->duration_seconds() > 0)
    {
        record.expires_at = now + request->duration_seconds();
    }
    else
    {
        record.expires_at = 0;  // WARNING / 永久封禁
    }
    const uint64_t sequence = g_punishment_sequence.fetch_add(1) % 1000000ULL;
    record.punishment_id = now * 1000000ULL + sequence;

    if (!admin_repository_->SavePunishment(record))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_punishment_id(record.punishment_id);
    response->set_target_steam_id(request->target_steam_id());
    response->set_punishment_type(request->punishment_type());
    response->set_expires_at(record.expires_at);
    // 处罚生效即开 7 天申诉窗口（永久封禁同样给窗口）
    response->set_appeal_deadline(now + ADMIN_APPEAL_WINDOW_SECONDS);
    response->set_replayed(false);

    const uint64_t idem_expires =
        now + static_cast<uint64_t>(limits_.idempotency_ttl_days) * 86400ULL;
    admin_repository_->SaveIdempotency(request->operator_id(), request->idempotency_key(),
                                       "ApplyPunishment", request_hash, ToJson(*response), now,
                                       idem_expires);

    LOG_INFO("Admin ApplyPunishment: target={} type={} expires={} operator={} error=0",
             request->target_steam_id(), punishment_type, record.expires_at,
             request->operator_id());
    return grpc::Status::OK;
}
