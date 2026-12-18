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
};
