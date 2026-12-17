#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>

class TowerClimbServiceImpl final : public ::TowerClimbService::Service
{
public:
    TowerClimbServiceImpl();
    ~TowerClimbServiceImpl() override;

    grpc::Status GetTowerProgress(
        grpc::ServerContext* context,
        const ::GetTowerProgressRequest* request,
        ::GetTowerProgressResponse* response) override;

    grpc::Status GenerateFloor(
        grpc::ServerContext* context,
        const ::GenerateFloorRequest* request,
        ::GenerateFloorResponse* response) override;

    grpc::Status CompleteFloor(
        grpc::ServerContext* context,
        const ::CompleteFloorRequest* request,
        ::CompleteFloorResponse* response) override;

    grpc::Status SaveProgress(
        grpc::ServerContext* context,
        const ::SaveProgressRequest* request,
        ::SaveProgressResponse* response) override;

    grpc::Status GetFloorReward(
        grpc::ServerContext* context,
        const ::GetFloorRewardRequest* request,
        ::GetFloorRewardResponse* response) override;
};