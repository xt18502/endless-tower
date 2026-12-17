#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>
#include <vector>

class SkillResonanceServiceImpl final : public ::SkillResonanceService::Service
{
public:
    SkillResonanceServiceImpl();
    ~SkillResonanceServiceImpl() override;

    grpc::Status CheckResonance(
        grpc::ServerContext* context,
        const ::CheckResonanceRequest* request,
        ::CheckResonanceResponse* response) override;

    grpc::Status GetResonanceList(
        grpc::ServerContext* context,
        const ::GetResonanceListRequest* request,
        ::GetResonanceListResponse* response) override;

    grpc::Status GetResonanceBonus(
        grpc::ServerContext* context,
        const ::GetResonanceBonusRequest* request,
        ::GetResonanceBonusResponse* response) override;
};