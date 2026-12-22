#pragma once

#include "tower_climb.grpc.pb.h"

// V2：8003 进程内的 MatchmakingService 骨架，与 TowerClimbService（Run）同进程同端口。
// 匹配不直连 DS；本阶段 4 个 RPC 统一返回 UNIMPLEMENTED。
class MatchmakingServiceImpl final : public ::TowerClimbService::MatchmakingService::Service
{
public:
    MatchmakingServiceImpl() = default;
    ~MatchmakingServiceImpl() override = default;

    grpc::Status CreateMatchTicket(
        grpc::ServerContext* context,
        const ::TowerClimbService::CreateMatchTicketRequest* request,
        ::TowerClimbService::CreateMatchTicketResponse* response) override;

    grpc::Status CancelMatchTicket(
        grpc::ServerContext* context,
        const ::TowerClimbService::CancelMatchTicketRequest* request,
        ::TowerClimbService::CancelMatchTicketResponse* response) override;

    grpc::Status GetMatchStatus(
        grpc::ServerContext* context,
        const ::TowerClimbService::GetMatchStatusRequest* request,
        ::TowerClimbService::GetMatchStatusResponse* response) override;

    grpc::Status RespondMatchFound(
        grpc::ServerContext* context,
        const ::TowerClimbService::RespondMatchFoundRequest* request,
        ::TowerClimbService::RespondMatchFoundResponse* response) override;
};
