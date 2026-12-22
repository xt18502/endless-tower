#pragma once

#include "tower_climb.grpc.pb.h"
#include <memory>
#include <string>

class TowerClimbServiceImpl final : public ::TowerClimbService::TowerClimbService::Service
{
public:
    TowerClimbServiceImpl();
    ~TowerClimbServiceImpl() override;

    grpc::Status GetTowerProgress(
        grpc::ServerContext* context,
        const ::TowerClimbService::GetTowerProgressRequest* request,
        ::TowerClimbService::GetTowerProgressResponse* response) override;

    grpc::Status GenerateFloor(
        grpc::ServerContext* context,
        const ::TowerClimbService::GenerateFloorRequest* request,
        ::TowerClimbService::GenerateFloorResponse* response) override;

    grpc::Status CompleteFloor(
        grpc::ServerContext* context,
        const ::TowerClimbService::CompleteFloorRequest* request,
        ::TowerClimbService::CompleteFloorResponse* response) override;

    grpc::Status SaveProgress(
        grpc::ServerContext* context,
        const ::TowerClimbService::SaveProgressRequest* request,
        ::TowerClimbService::SaveProgressResponse* response) override;

    grpc::Status GetFloorReward(
        grpc::ServerContext* context,
        const ::TowerClimbService::GetFloorRewardRequest* request,
        ::TowerClimbService::GetFloorRewardResponse* response) override;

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

    grpc::Status ConfirmMatchFound(
        grpc::ServerContext* context,
        const ::TowerClimbService::ConfirmMatchFoundRequest* request,
        ::TowerClimbService::ConfirmMatchFoundResponse* response) override;

    grpc::Status BlockPlayer(
        grpc::ServerContext* context,
        const ::TowerClimbService::BlockPlayerRequest* request,
        ::TowerClimbService::BlockPlayerResponse* response) override;

    grpc::Status UnblockPlayer(
        grpc::ServerContext* context,
        const ::TowerClimbService::UnblockPlayerRequest* request,
        ::TowerClimbService::UnblockPlayerResponse* response) override;

    grpc::Status GetBlocklist(
        grpc::ServerContext* context,
        const ::TowerClimbService::GetBlocklistRequest* request,
        ::TowerClimbService::GetBlocklistResponse* response) override;
};