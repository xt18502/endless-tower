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

    // 客户端 PCG 生成完成后登记布局摘要，服务端只保存摘要用于结算比对
    grpc::Status ReportFloorLayout(
        grpc::ServerContext* context,
        const ::TowerClimbService::ReportFloorLayoutRequest* request,
        ::TowerClimbService::ReportFloorLayoutResponse* response) override;

    // 赛季重置编排第 8 步：清空赛季爬塔进度（保留全时段最高层）
    grpc::Status ResetSeasonProgress(
        grpc::ServerContext* context,
        const ::TowerClimbService::ResetSeasonProgressRequest* request,
        ::TowerClimbService::ResetSeasonProgressResponse* response) override;
};
