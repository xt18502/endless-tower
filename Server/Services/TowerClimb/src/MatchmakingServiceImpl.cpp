#include "MatchmakingServiceImpl.h"
#include "../../../Common/include/Logger.h"

#include <string>

namespace
{
grpc::Status NotImplementedYet(const char* method, const char* todo)
{
    LOG_WARN("MatchmakingService.{} is registered but not implemented yet ({})", method, todo);
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED,
                        std::string("TODO: MatchmakingService.") + method);
}
}

grpc::Status MatchmakingServiceImpl::CreateMatchTicket(
    grpc::ServerContext* context,
    const ::TowerClimbService::CreateMatchTicketRequest* request,
    ::TowerClimbService::CreateMatchTicketResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 匹配排队)：写 match_ticket 并进入匹配池，party_size 1–4 满员才开
    return NotImplementedYet("CreateMatchTicket", "V2 匹配排队");
}

grpc::Status MatchmakingServiceImpl::CancelMatchTicket(
    grpc::ServerContext* context,
    const ::TowerClimbService::CancelMatchTicketRequest* request,
    ::TowerClimbService::CancelMatchTicketResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 取消匹配)：仅允许取消自己仍在排队中的 ticket
    return NotImplementedYet("CancelMatchTicket", "V2 取消匹配");
}

grpc::Status MatchmakingServiceImpl::GetMatchStatus(
    grpc::ServerContext* context,
    const ::TowerClimbService::GetMatchStatusRequest* request,
    ::TowerClimbService::GetMatchStatusResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 匹配状态)：返回排队/已匹配/已取消/已过期与 MatchFound 结果
    return NotImplementedYet("GetMatchStatus", "V2 匹配状态查询");
}

grpc::Status MatchmakingServiceImpl::RespondMatchFound(
    grpc::ServerContext* context,
    const ::TowerClimbService::RespondMatchFoundRequest* request,
    ::TowerClimbService::RespondMatchFoundResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 匹配应答)：accepted=false 表示拒绝，需释放名额并把其他成员放回队列
    return NotImplementedYet("RespondMatchFound", "V2 匹配结果应答");
}
