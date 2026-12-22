#pragma once

#include "IMatchmakingRepository.h"
#include "tower_climb.grpc.pb.h"

#include <memory>

// 8003 匹配 service：与 TowerClimbService（Run）同进程同端口，匹配不直连 DS。
class MatchmakingServiceImpl final : public ::TowerClimbService::MatchmakingService::Service
{
public:
    explicit MatchmakingServiceImpl(std::shared_ptr<IMatchmakingRepository> repository);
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

private:
    std::shared_ptr<IMatchmakingRepository> repository_;
};
