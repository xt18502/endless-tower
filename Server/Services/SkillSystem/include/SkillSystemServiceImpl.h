#pragma once

#include "skill_system.grpc.pb.h"

#include "ISkillVariantRepository.h"
#include "VariantCatalog.h"
#include "../../Common/include/IItemConsumer.h"

#include <string>
#include <memory>

class SkillSystemServiceImpl final : public ::SkillSystemService::SkillSystemService::Service
{
public:
    SkillSystemServiceImpl();
    SkillSystemServiceImpl(std::shared_ptr<ISkillVariantRepository> variant_repository,
                           std::shared_ptr<IItemConsumer> item_consumer,
                           std::shared_ptr<VariantCatalog> variant_catalog = nullptr);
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

    grpc::Status UnlockVariant(
        grpc::ServerContext* context,
        const ::SkillSystemService::UnlockVariantRequest* request,
        ::SkillSystemService::UnlockVariantResponse* response) override;

private:
    std::shared_ptr<ISkillVariantRepository> variant_repository_;
    std::shared_ptr<IItemConsumer> item_consumer_;
    std::shared_ptr<VariantCatalog> variant_catalog_;
};