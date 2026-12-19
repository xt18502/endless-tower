#pragma once

#include "combat.grpc.pb.h"

// 战斗服务：注册在 TowerClimb 进程（8003），与爬塔服务共享同一 Redis/进度数据。
// 凭据链路：BeginCombat -> SubmitCombatResult(产 settlement_id) -> TowerClimbService.CompleteFloor 消费。
class CombatServiceImpl final : public ::CombatService::CombatService::Service
{
public:
    grpc::Status BeginCombat(grpc::ServerContext* context,
                             const ::CombatService::BeginCombatRequest* request,
                             ::CombatService::BeginCombatResponse* response) override;

    grpc::Status SubmitCombatResult(grpc::ServerContext* context,
                                    const ::CombatService::SubmitCombatResultRequest* request,
                                    ::CombatService::SubmitCombatResultResponse* response) override;

    grpc::Status GetCombatSettlement(grpc::ServerContext* context,
                                     const ::CombatService::GetCombatSettlementRequest* request,
                                     ::CombatService::GetCombatSettlementResponse* response) override;
};
