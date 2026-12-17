#pragma once

#include <grpc++/grpc++.h>
#include <string>
#include <memory>

class SkillSystemServiceImpl final : public ::SkillSystemService::Service
{
public:
    SkillSystemServiceImpl();
    ~SkillSystemServiceImpl() override;

    grpc::Status GetPlayerSkills(
        grpc::ServerContext* context,
        const ::GetPlayerSkillsRequest* request,
        ::GetPlayerSkillsResponse* response) override;

    grpc::Status EquipSkill(
        grpc::ServerContext* context,
        const ::EquipSkillRequest* request,
        ::EquipSkillResponse* response) override;

    grpc::Status UpgradeSkill(
        grpc::ServerContext* context,
        const ::UpgradeSkillRequest* request,
        ::UpgradeSkillResponse* response) override;

    grpc::Status UpdateProficiency(
        grpc::ServerContext* context,
        const ::UpdateProficiencyRequest* request,
        ::UpdateProficiencyResponse* response) override;

    grpc::Status GetSkillInfo(
        grpc::ServerContext* context,
        const ::GetSkillInfoRequest* request,
        ::GetSkillInfoResponse* response) override;
};