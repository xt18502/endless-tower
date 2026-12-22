#include "SkillResonanceServiceImpl.h"
#include "ResonanceManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

SkillResonanceServiceImpl::SkillResonanceServiceImpl()
{
}

SkillResonanceServiceImpl::~SkillResonanceServiceImpl()
{
}

grpc::Status SkillResonanceServiceImpl::CheckResonance(
    grpc::ServerContext* context,
    const ::SkillResonanceService::CheckResonanceRequest* request,
    ::SkillResonanceService::CheckResonanceResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("CheckResonance request: steam_id={}", steam_id);

    std::vector<std::string> equipped_tags;
    for (int i = 0; i < request->equipped_tags_size(); ++i)
    {
        equipped_tags.push_back(request->equipped_tags(i));
    }

    auto resonance_type = ResonanceManager::Instance().CheckResonance(equipped_tags);
    auto bonus = ResonanceManager::Instance().CalculateResonanceBonus(equipped_tags, request->skill_level());

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_resonance_type(static_cast<uint32_t>(resonance_type));
    response->set_bonus_effect(bonus);

    return grpc::Status::OK;
}

grpc::Status SkillResonanceServiceImpl::GetResonanceList(
    grpc::ServerContext* context,
    const ::SkillResonanceService::GetResonanceListRequest* request,
    ::SkillResonanceService::GetResonanceListResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("GetResonanceList request: steam_id={}", steam_id);

    auto resonances = ResonanceManager::Instance().GetUnlockedResonances(steam_id);

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& resonance : resonances)
    {
        auto* entry = response->add_resonances();
        entry->set_resonance_id(resonance->id);
        entry->set_resonance_type(static_cast<uint32_t>(resonance->type));
        entry->set_unlocked(true);
    }

    return grpc::Status::OK;
}

grpc::Status SkillResonanceServiceImpl::GetResonanceBonus(
    grpc::ServerContext* context,
    const ::SkillResonanceService::GetResonanceBonusRequest* request,
    ::SkillResonanceService::GetResonanceBonusResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("GetResonanceBonus request: steam_id={}", steam_id);

    std::vector<std::string> equipped_tags;
    for (int i = 0; i < request->equipped_tags_size(); ++i)
    {
        equipped_tags.push_back(request->equipped_tags(i));
    }

    auto bonus = ResonanceManager::Instance().CalculateResonanceBonus(equipped_tags, request->skill_level());

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_total_bonus(bonus);

    return grpc::Status::OK;
}