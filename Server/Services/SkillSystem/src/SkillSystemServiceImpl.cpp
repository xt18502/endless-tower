#include "SkillSystemServiceImpl.h"
#include "SkillManager.h"
#include "SkillProficiencyManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

SkillSystemServiceImpl::SkillSystemServiceImpl()
{
}

SkillSystemServiceImpl::~SkillSystemServiceImpl()
{
}

grpc::Status SkillSystemServiceImpl::GetPlayerSkills(
    grpc::ServerContext* context,
    const ::SkillSystemService::GetPlayerSkillsRequest* request,
    ::SkillSystemService::GetPlayerSkillsResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("GetPlayerSkills request: steam_id={}", steam_id);

    auto skills = SkillManager::Instance().GetPlayerSkills(steam_id);

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& skill : skills)
    {
        auto* player_skill = response->add_skills();
        player_skill->set_skill_id(skill->skill_id);
        player_skill->set_level(skill->level);
        player_skill->set_proficiency(skill->proficiency);
        player_skill->set_is_equipped(skill->is_equipped);
        player_skill->set_slot_index(skill->slot_index);
    }

    return grpc::Status::OK;
}

grpc::Status SkillSystemServiceImpl::EquipSkill(
    grpc::ServerContext* context,
    const ::SkillSystemService::EquipSkillRequest* request,
    ::SkillSystemService::EquipSkillResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t skill_id = request->skill_id();
    uint32_t slot_index = request->slot_index();
    bool equip = request->equip();

    LOG_INFO("EquipSkill request: steam_id={}, skill_id={}, slot={}, equip={}",
             steam_id, skill_id, slot_index, equip);

    if (equip && !SkillManager::Instance().CanEquipSkill(steam_id, slot_index))
    {
        response->set_error_code(ErrorCode::FAILED);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    return grpc::Status::OK;
}

grpc::Status SkillSystemServiceImpl::UpgradeSkill(
    grpc::ServerContext* context,
    const ::SkillSystemService::UpgradeSkillRequest* request,
    ::SkillSystemService::UpgradeSkillResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t skill_id = request->skill_id();

    LOG_INFO("UpgradeSkill request: steam_id={}, skill_id={}", steam_id, skill_id);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_new_level(request->current_level() + 1);

    return grpc::Status::OK;
}

grpc::Status SkillSystemServiceImpl::UpdateProficiency(
    grpc::ServerContext* context,
    const ::SkillSystemService::UpdateProficiencyRequest* request,
    ::SkillSystemService::UpdateProficiencyResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t skill_id = request->skill_id();
    uint32_t exp = request->exp();

    LOG_INFO("UpdateProficiency request: steam_id={}, skill_id={}, exp={}",
             steam_id, skill_id, exp);

    if (SkillProficiencyManager::Instance().AddProficiencyExp(steam_id, skill_id, exp))
    {
        response->set_error_code(ErrorCode::SUCCESS);
        auto proficiency = SkillProficiencyManager::Instance().GetProficiency(steam_id, skill_id);
        if (proficiency)
        {
            response->set_proficiency_level(proficiency->proficiency_level);
            response->set_current_exp(proficiency->current_exp);
        }
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status SkillSystemServiceImpl::GetSkillInfo(
    grpc::ServerContext* context,
    const ::SkillSystemService::GetSkillInfoRequest* request,
    ::SkillSystemService::GetSkillInfoResponse* response)
{
    uint32_t skill_id = request->skill_id();

    LOG_INFO("GetSkillInfo request: skill_id={}", skill_id);

    auto skill_data = SkillManager::Instance().GetSkillData(skill_id);
    if (!skill_data)
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_skill_id(skill_data->skill_id);
    response->set_skill_name(skill_data->skill_name);
    response->set_rarity(static_cast<uint32_t>(skill_data->rarity));
    response->set_base_effect(skill_data->base_effect);

    return grpc::Status::OK;
}
grpc::Status SkillSystemServiceImpl::UnlockVariant(
    grpc::ServerContext* context,
    const ::SkillSystemService::UnlockVariantRequest* request,
    ::SkillSystemService::UnlockVariantResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 技能变体解锁)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("SkillSystemService.UnlockVariant is registered but not implemented yet (V2 技能变体解锁)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: SkillSystemService.UnlockVariant");
}
