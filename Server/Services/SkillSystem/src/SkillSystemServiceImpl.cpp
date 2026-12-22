#include "SkillSystemServiceImpl.h"
#include "VariantTypes.h"
#include "SkillManager.h"
#include "SkillProficiencyManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

SkillSystemServiceImpl::SkillSystemServiceImpl()
{
}

SkillSystemServiceImpl::SkillSystemServiceImpl(
    std::shared_ptr<ISkillVariantRepository> variant_repository,
    std::shared_ptr<IItemConsumer> item_consumer,
    std::shared_ptr<VariantCatalog> variant_catalog)
    : variant_repository_(std::move(variant_repository)),
      item_consumer_(std::move(item_consumer)),
      variant_catalog_(std::move(variant_catalog))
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
    if (!variant_repository_ || !item_consumer_)
    {
        LOG_ERROR("UnlockVariant unavailable: dependencies not wired");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    if (request->steam_id() == 0 || request->skill_id() == 0 || request->variant_id() == 0 ||
        request->idempotency_key().empty() || request->idempotency_key().size() > 96)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 已解锁直接返回（幂等，不重复扣材料）
    if (variant_repository_->IsUnlocked(request->steam_id(), request->skill_id(),
                                        request->variant_id()))
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_unlocked(true);
        response->set_unlocked_variant_count(variant_repository_->CountUnlocked(request->steam_id()));
        return grpc::Status::OK;
    }

    // 赛季变体判定：优先读变体配置，配置缺失或未收录时回退 variant_id >= 1000
    const bool season = variant_catalog_ ? variant_catalog_->IsSeasonVariant(request->variant_id())
                                         : IsSeasonVariant(request->variant_id());
    const ConsumeLine line = season
                                 ? ConsumeLine{VARIANT_SEASON_MATERIAL_ITEM_ID,
                                               VARIANT_SEASON_MATERIAL_COST}
                                 : ConsumeLine{VARIANT_SKILL_TOME_ITEM_ID, VARIANT_SKILL_TOME_COST};

    std::string detail;
    const int32_t consume_error =
        item_consumer_->Consume(request->steam_id(), {line}, 2 /*CONSUME_REASON_VARIANT_UNLOCK*/,
                                "variant:" + request->idempotency_key(), &detail);
    if (consume_error != 0)
    {
        response->set_error_code(consume_error);
        response->set_unlocked(false);
        LOG_WARN("UnlockVariant consume failed: steam_id={}, skill_id={}, variant_id={}, error={}, "
                 "detail={}",
                 request->steam_id(), request->skill_id(), request->variant_id(), consume_error,
                 detail);
        return grpc::Status::OK;
    }

    if (!variant_repository_->Unlock(request->steam_id(), request->skill_id(),
                                     request->variant_id()))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        response->set_unlocked(false);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_unlocked(true);
    response->set_unlocked_variant_count(variant_repository_->CountUnlocked(request->steam_id()));

    LOG_INFO("UnlockVariant: steam_id={}, skill_id={}, variant_id={}, season={}, item={}x{}, count={}",
             request->steam_id(), request->skill_id(), request->variant_id(), season, line.item_id,
             line.count, response->unlocked_variant_count());
    return grpc::Status::OK;
}
