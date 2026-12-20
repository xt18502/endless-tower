#pragma once

#include "skill_resonance.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>
#include <vector>

class SkillResonanceServiceImpl final : public ::SkillResonanceService::SkillResonanceService::Service
{
public:
    SkillResonanceServiceImpl();
    ~SkillResonanceServiceImpl() override;

    grpc::Status CheckResonance(
        grpc::ServerContext* context,
        const ::SkillResonanceService::CheckResonanceRequest* request,
        ::SkillResonanceService::CheckResonanceResponse* response) override;

    grpc::Status GetResonanceList(
        grpc::ServerContext* context,
        const ::SkillResonanceService::GetResonanceListRequest* request,
        ::SkillResonanceService::GetResonanceListResponse* response) override;

    grpc::Status GetResonanceBonus(
        grpc::ServerContext* context,
        const ::SkillResonanceService::GetResonanceBonusRequest* request,
        ::SkillResonanceService::GetResonanceBonusResponse* response) override;

    // 赛季重置编排第 7 步：只清 season_id 标记，图鉴解锁状态保留
    grpc::Status ResetSeasonCodex(
        grpc::ServerContext* context,
        const ::SkillResonanceService::ResetSeasonCodexRequest* request,
        ::SkillResonanceService::ResetSeasonCodexResponse* response) override;

    grpc::Status UnlockResonance(
        grpc::ServerContext* context,
        const ::SkillResonanceService::UnlockResonanceRequest* request,
        ::SkillResonanceService::UnlockResonanceResponse* response) override;

    grpc::Status EquipResonance(
        grpc::ServerContext* context,
        const ::SkillResonanceService::EquipResonanceRequest* request,
        ::SkillResonanceService::EquipResonanceResponse* response) override;

    grpc::Status GetResonanceCodex(
        grpc::ServerContext* context,
        const ::SkillResonanceService::GetResonanceCodexRequest* request,
        ::SkillResonanceService::GetResonanceCodexResponse* response) override;
};
