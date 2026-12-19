#pragma once

#include "skill_system.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

class SkillSystemServiceImpl final : public ::SkillSystemService::SkillSystemService::Service
{
public:
    SkillSystemServiceImpl();
    ~SkillSystemServiceImpl() override;

    grpc::Status GetPlayerSkills(
        grpc::ServerContext* context,
        const ::SkillSystemService::GetPlayerSkillsRequest* request,
        ::SkillSystemService::GetPlayerSkillsResponse* response) override;

    grpc::Status EquipSkill(
        grpc::ServerContext* context,
        const ::SkillSystemService::EquipSkillRequest* request,
        ::SkillSystemService::EquipSkillResponse* response) override;

    grpc::Status UpgradeSkill(
        grpc::ServerContext* context,
        const ::SkillSystemService::UpgradeSkillRequest* request,
        ::SkillSystemService::UpgradeSkillResponse* response) override;

    grpc::Status UpdateProficiency(
        grpc::ServerContext* context,
        const ::SkillSystemService::UpdateProficiencyRequest* request,
        ::SkillSystemService::UpdateProficiencyResponse* response) override;

    grpc::Status GetSkillInfo(
        grpc::ServerContext* context,
        const ::SkillSystemService::GetSkillInfoRequest* request,
        ::SkillSystemService::GetSkillInfoResponse* response) override;

    // 已装备技能的标签集合，供共鸣判定与塔层参数生成使用
    grpc::Status GetSkillTags(
        grpc::ServerContext* context,
        const ::SkillSystemService::GetSkillTagsRequest* request,
        ::SkillSystemService::GetSkillTagsResponse* response) override;

    // 赛季重置编排第 5 步：回收赛季专属技能（等级/熟练度/装备位重置）
    grpc::Status ResetSeasonSkills(
        grpc::ServerContext* context,
        const ::SkillSystemService::ResetSeasonSkillsRequest* request,
        ::SkillSystemService::ResetSeasonSkillsResponse* response) override;
};
