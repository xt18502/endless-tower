#include "SkillResonanceServiceImpl.h"
#include "ResonanceManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/SeasonReset.h"
#include "../../../Common/include/SteamIdentity.h"
#include "../../../Common/include/TimeUtil.h"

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

grpc::Status SkillResonanceServiceImpl::ResetSeasonCodex(
    grpc::ServerContext* context,
    const ::SkillResonanceService::ResetSeasonCodexRequest* request,
    ::SkillResonanceService::ResetSeasonCodexResponse* response)
{
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = request->season_id();
    const uint32_t step = request->step();

    LOG_INFO("ResetSeasonCodex request: steam_id={}, season_id={}, step={}", steam_id, season_id, step);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (season_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    auto guard = SeasonReset::Begin(steam_id, season_id, step);
    if (guard.already_done)
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_reset_state(1);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 图鉴解锁状态保留，只清赛季归属标记（文档第 7 步）
    const std::string sql = "UPDATE resonance_codex SET season_id=0, update_time=" +
                            std::to_string(TimeUtil::NowSeconds()) + " WHERE steam_id=" +
                            std::to_string(steam_id) + " AND season_id<>0";
    if (!conn->Execute(sql))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const bool changed = conn->GetAffectedRows() > 0;
    SeasonReset::Finish(steam_id, season_id, step, changed ? "cleared=1" : "noop=1");

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_reset_state(changed ? 0 : 1);
    return grpc::Status::OK;
}