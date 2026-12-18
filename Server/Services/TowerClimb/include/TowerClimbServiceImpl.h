#pragma once

#include "tower_climb.grpc.pb.h"

#include <grpcpp/grpcpp.h>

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
};
