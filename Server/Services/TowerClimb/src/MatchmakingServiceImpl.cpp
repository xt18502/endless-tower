#include "MatchmakingServiceImpl.h"

#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

namespace
{
void FillTicket(const MatchTicketRecord& record, ::TowerClimbService::MatchTicket* target)
{
    target->set_ticket_id(record.ticket_id);
    target->set_steam_id(record.steam_id);
    target->set_tower_floor(record.tower_floor);
    target->set_party_size(record.party_size);
    target->set_power_score(record.power_score);
    for (const auto tag : record.selected_tags)
    {
        target->add_selected_tags(tag);
    }
    target->set_created_at(record.created_at);
    target->set_expires_at(record.expires_at);
    target->set_status(record.status);
    target->set_tower_id(record.tower_id);
    target->set_start_floor(record.start_floor);
    target->set_mode(record.mode);
    target->set_party_id(record.party_id);
}

void FillMatch(const MatchFoundRecord& record, ::TowerClimbService::MatchFound* target)
{
    target->set_match_id(record.match_id);
    target->set_ticket_id(record.ticket_id);
    target->set_tower_floor(record.tower_floor);
    for (const auto steam_id : record.steam_ids)
    {
        target->add_steam_ids(steam_id);
    }
    target->set_confirm_deadline(record.confirm_deadline);
}
}

MatchmakingServiceImpl::MatchmakingServiceImpl(std::shared_ptr<IMatchmakingRepository> repository)
    : repository_(std::move(repository))
{
}

grpc::Status MatchmakingServiceImpl::CreateMatchTicket(
    grpc::ServerContext* context,
    const ::TowerClimbService::CreateMatchTicketRequest* request,
    ::TowerClimbService::CreateMatchTicketResponse* response)
{
    (void)context;

    const uint32_t party_size = request->party_size();
    const uint32_t mode = request->mode();
    const uint32_t start_floor =
        request->start_floor() != 0 ? request->start_floor() : request->tower_floor();

    if (request->steam_id() == 0 || request->tower_id().empty() || party_size < 1 ||
        party_size > MATCH_PARTY_MAX || mode > MATCH_MODE_INFINITE || start_floor == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 发起时三项校验：塔门已开、发起者可挑战上界 ≥ 起始层、赛季塔已开放
    if (!repository_->IsGateOpen(request->steam_id(), request->tower_id()))
    {
        response->set_error_code(ErrorCode::MATCH_GATE_NOT_OPEN);
        LOG_INFO("CreateMatchTicket rejected: gate not open, steam_id={}, tower={}",
                 request->steam_id(), request->tower_id());
        return grpc::Status::OK;
    }

    if (repository_->GetPlayerMaxFloor(request->steam_id()) < start_floor)
    {
        response->set_error_code(ErrorCode::MATCH_FLOOR_EXCEEDED);
        LOG_INFO("CreateMatchTicket rejected: floor exceeded, steam_id={}, start_floor={}",
                 request->steam_id(), start_floor);
        return grpc::Status::OK;
    }

    if (mode == MATCH_MODE_SEASON && !repository_->IsSeasonOpen(request->tower_id()))
    {
        response->set_error_code(ErrorCode::MATCH_SEASON_NOT_OPEN);
        return grpc::Status::OK;
    }

    // 无限塔只允许好友组队：必须携带 party_id
    if (mode == MATCH_MODE_INFINITE && request->party_id().empty())
    {
        response->set_error_code(ErrorCode::MATCH_FRIENDS_ONLY);
        return grpc::Status::OK;
    }

    CreateTicketParams params;
    params.steam_id = request->steam_id();
    params.tower_id = request->tower_id();
    params.tower_floor = request->tower_floor();
    params.start_floor = start_floor;
    params.mode = mode;
    params.party_id = request->party_id();
    params.party_size = party_size;
    params.power_score = request->power_score();
    for (const auto tag : request->selected_tags())
    {
        params.selected_tags.push_back(tag);
    }

    const TicketResult result = repository_->CreateTicket(params);
    response->set_error_code(result.error_code);
    if (result.error_code == 0)
    {
        FillTicket(result.ticket, response->mutable_ticket());
    }

    LOG_INFO("CreateMatchTicket: steam_id={}, tower={}, floor={}, mode={}, party_size={}, "
             "ticket={}, matched={}, error={}",
             request->steam_id(), request->tower_id(), start_floor, mode, party_size,
             result.ticket.ticket_id, result.matched, result.error_code);
    return grpc::Status::OK;
}

grpc::Status MatchmakingServiceImpl::CancelMatchTicket(
    grpc::ServerContext* context,
    const ::TowerClimbService::CancelMatchTicketRequest* request,
    ::TowerClimbService::CancelMatchTicketResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || request->ticket_id().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const CancelTicketResult result =
        repository_->Cancel(request->steam_id(), request->ticket_id());
    response->set_error_code(result.error_code);

    LOG_INFO("CancelMatchTicket: steam_id={}, ticket={}, error={}", request->steam_id(),
             request->ticket_id(), result.error_code);
    return grpc::Status::OK;
}

grpc::Status MatchmakingServiceImpl::GetMatchStatus(
    grpc::ServerContext* context,
    const ::TowerClimbService::GetMatchStatusRequest* request,
    ::TowerClimbService::GetMatchStatusResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || request->ticket_id().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const TicketResult result = repository_->GetStatus(request->steam_id(), request->ticket_id());
    response->set_error_code(result.error_code);
    if (result.error_code == 0)
    {
        FillTicket(result.ticket, response->mutable_ticket());
        if (result.matched)
        {
            FillMatch(result.match, response->mutable_match());
        }
    }
    return grpc::Status::OK;
}

grpc::Status MatchmakingServiceImpl::RespondMatchFound(
    grpc::ServerContext* context,
    const ::TowerClimbService::RespondMatchFoundRequest* request,
    ::TowerClimbService::RespondMatchFoundResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || request->match_id().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const RespondResult result =
        repository_->Respond(request->steam_id(), request->match_id(), request->accepted());
    response->set_error_code(result.error_code);
    response->set_run_id(result.run_id);

    LOG_INFO("RespondMatchFound: steam_id={}, match={}, accepted={}, error={}", request->steam_id(),
             request->match_id(), request->accepted(), result.error_code);
    return grpc::Status::OK;
}
