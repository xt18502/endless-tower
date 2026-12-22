#pragma once

#include "IMatchmakingRepository.h"
#include "tower_climb.grpc.pb.h"

#include <memory>
#include <string>

class TowerClimbServiceImpl final : public ::TowerClimbService::TowerClimbService::Service
{
public:
    explicit TowerClimbServiceImpl(std::shared_ptr<IMatchmakingRepository> repository);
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
    std::shared_ptr<IMatchmakingRepository> repository_;
};