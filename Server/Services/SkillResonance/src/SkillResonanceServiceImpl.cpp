#include "SkillResonanceServiceImpl.h"
#include "ResonanceManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/ConfigManager.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/IdempotencyStore.h"
#include "../../../Common/include/SeasonReset.h"
#include "../../../Common/include/ServiceClient.h"
#include "../../../Common/include/SteamIdentity.h"
#include "../../../Common/include/TimeUtil.h"

#include "skill_system.grpc.pb.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <map>

namespace
{
    constexpr uint32_t kDefaultUnlockTtlSeconds = 7 * 24 * 3600;
    constexpr uint32_t kDefaultSeasonId = 1;

    std::string UnlockKey(uint64_t steam_id, uint32_t resonance_id, const std::string& request_key)
    {
        if (!request_key.empty())
        {
            return "resonance:unlock:" + std::to_string(steam_id) + ":" + request_key;
        }
        return "resonance:unlock:" + std::to_string(steam_id) + ":" + std::to_string(resonance_id);
    }

    // 从 SkillSystem 取标签/等级/熟练度（RPC，不直读对方表）；
    // RPC 不可用时退回请求里带的标签，保证老客户端仍可自检
    ResonanceProfile BuildProfile(grpc::ServerContext* context, uint64_t steam_id,
                                  const std::vector<std::string>& fallback_tags, uint32_t fallback_level)
    {
        (void)context;
        ResonanceProfile profile;
        profile.min_skill_level = fallback_level;

        auto client = ServiceClient::Instance().GetClient("SkillSystemService");
        if (!client)
        {
            profile.tags = fallback_tags;
            LOG_WARN("SkillSystemService 通道不可用，共鸣校验退回请求标签: steam_id={}", steam_id);
            return profile;
        }

        auto stub = ::SkillSystemService::SkillSystemService::NewStub(client->GetChannel());

        {
            grpc::ClientContext rpc_context;
            SteamIdentity::ApplyInternalMetadata(rpc_context, steam_id);
            rpc_context.set_deadline(std::chrono::system_clock::now() + std::chrono::milliseconds(2000));

            ::SkillSystemService::GetSkillTagsRequest request;
            ::SkillSystemService::GetSkillTagsResponse response;
            request.set_steam_id(steam_id);
            if (stub->GetSkillTags(&rpc_context, request, &response).ok()
                && response.error_code() == ErrorCode::SUCCESS)
            {
                for (int i = 0; i < response.equipped_tags_size(); ++i)
                {
                    profile.tags.push_back(response.equipped_tags(i));
                }
            }
        }

        {
            grpc::ClientContext rpc_context;
            SteamIdentity::ApplyInternalMetadata(rpc_context, steam_id);
            rpc_context.set_deadline(std::chrono::system_clock::now() + std::chrono::milliseconds(2000));

            ::SkillSystemService::GetPlayerSkillsRequest request;
            ::SkillSystemService::GetPlayerSkillsResponse response;
            request.set_steam_id(steam_id);
            if (stub->GetPlayerSkills(&rpc_context, request, &response).ok()
                && response.error_code() == ErrorCode::SUCCESS)
            {
                bool first = true;
                for (const auto& skill : response.skills())
                {
                    if (!skill.is_equipped()) continue;
                    profile.equipped_skill_ids.push_back(skill.skill_id());
                    if (first)
                    {
                        profile.min_skill_level = skill.level();
                        profile.min_proficiency = skill.proficiency();
                        first = false;
                    }
                    else
                    {
                        profile.min_skill_level = std::min(profile.min_skill_level, skill.level());
                        profile.min_proficiency = std::min(profile.min_proficiency, skill.proficiency());
                    }
                }
            }
        }

        if (profile.tags.empty())
        {
            profile.tags = fallback_tags;
        }
        if (profile.min_skill_level == 0)
        {
            profile.min_skill_level = fallback_level;
        }

        return profile;
    }
} // namespace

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

    LOG_INFO("CheckResonance request: steam_id={}, tags={}", steam_id, request->equipped_tags_size());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    std::vector<std::string> tags;
    for (int i = 0; i < request->equipped_tags_size(); ++i)
    {
        tags.push_back(request->equipped_tags(i));
    }
    const ResonanceProfile profile = BuildProfile(context, steam_id, tags, request->skill_level());

    const ResonanceType type = ResonanceManager::Instance().HighestMatch(profile);

    float bonus = 0.0f;
    for (const auto& entry : ResonanceManager::Instance().GetAllEntries())
    {
        if (entry->type == type && ResonanceManager::Instance().Matches(*entry, profile))
        {
            bonus = std::max(bonus, entry->bonus);
        }
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_resonance_type(static_cast<uint32_t>(type));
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

    std::map<uint32_t, bool> unlocked;
    for (const auto& record : ResonanceManager::Instance().GetPlayerResonances(steam_id))
    {
        unlocked[record.resonance_id] = record.unlocked;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& entry : ResonanceManager::Instance().GetAllEntries())
    {
        auto* info = response->add_resonances();
        info->set_resonance_id(entry->id);
        info->set_resonance_type(static_cast<uint32_t>(entry->type));
        info->set_unlocked(unlocked[entry->id]);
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

    std::vector<std::string> tags;
    for (int i = 0; i < request->equipped_tags_size(); ++i)
    {
        tags.push_back(request->equipped_tags(i));
    }
    const ResonanceProfile profile = BuildProfile(context, steam_id, tags, request->skill_level());
    const auto equipped = ResonanceManager::Instance().GetEquipped(steam_id);
    const float bonus = ResonanceManager::Instance().CalculatePermanentBonus(profile, equipped);

    // 常驻增益落 Redis，供 CharacterGrowth 等模块读取（属性表接入前先作为接口）
    ResonanceManager::Instance().RefreshPermanentBuff(steam_id, bonus);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_total_bonus(bonus);
    return grpc::Status::OK;
}

grpc::Status SkillResonanceServiceImpl::UnlockResonance(
    grpc::ServerContext* context,
    const ::SkillResonanceService::UnlockResonanceRequest* request,
    ::SkillResonanceService::UnlockResonanceResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t resonance_id = request->resonance_id();

    LOG_INFO("UnlockResonance request: steam_id={}, resonance_id={}", steam_id, resonance_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    auto entry = ResonanceManager::Instance().GetEntry(resonance_id);
    if (!entry || resonance_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const std::string idem_key = UnlockKey(steam_id, resonance_id, request->idempotency_key());
    auto lock = IdempotencyStore::LockKey(idem_key);
    std::string cached;
    if (IdempotencyStore::Lookup(idem_key, cached))
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_resonance_id(resonance_id);
        response->set_unlocked(true);
        response->set_reset_state(1);
        LOG_INFO("UnlockResonance 幂等命中: steam_id={} id={}", steam_id, resonance_id);
        return grpc::Status::OK;
    }

    // 解锁条件：当前装备/标签必须满足该共鸣的匹配规则
    const ResonanceProfile profile = BuildProfile(context, steam_id, {}, 1);
    if (!ResonanceManager::Instance().Matches(*entry, profile))
    {
        LOG_WARN("解锁共鸣条件不满足: steam_id={} resonance_id={}", steam_id, resonance_id);
        response->set_error_code(ErrorCode::RESONANCE_CONDITION_NOT_MET);
        response->set_resonance_id(resonance_id);
        return grpc::Status::OK;
    }

    const uint32_t season_id =
        ConfigManager::Instance().GetUint32("season", "current_season_id", kDefaultSeasonId);
    if (!ResonanceManager::Instance().UnlockResonance(steam_id, resonance_id, season_id))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    IdempotencyStore::Save(idem_key, "unlocked=1", kDefaultUnlockTtlSeconds);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_resonance_id(resonance_id);
    response->set_unlocked(true);
    response->set_reset_state(0);
    return grpc::Status::OK;
}

grpc::Status SkillResonanceServiceImpl::EquipResonance(
    grpc::ServerContext* context,
    const ::SkillResonanceService::EquipResonanceRequest* request,
    ::SkillResonanceService::EquipResonanceResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t resonance_id = request->resonance_id();
    const uint32_t slot_index = request->slot_index();

    LOG_INFO("EquipResonance request: steam_id={}, resonance_id={}, slot={}, priority={}, equip={}",
             steam_id, resonance_id, slot_index, request->priority(), request->equip());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (!ResonanceManager::Instance().GetEntry(resonance_id))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    auto equipped = ResonanceManager::Instance().GetEquipped(steam_id);

    if (!request->equip())
    {
        // 卸下：按共鸣 ID 移除，未装备时也算成功（幂等）
        equipped.erase(std::remove_if(equipped.begin(), equipped.end(),
                                      [resonance_id](const EquippedResonance& item) {
                                          return item.resonance_id == resonance_id;
                                      }),
                       equipped.end());
        ResonanceManager::Instance().SaveEquipped(steam_id, equipped);
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_equipped_count(static_cast<uint32_t>(equipped.size()));
        return grpc::Status::OK;
    }

    if (slot_index >= ResonanceManager::Instance().MaxSlots())
    {
        // 最多 3 组：槽位越界与槽位已满统一返回 4117
        response->set_error_code(ErrorCode::RESONANCE_SLOT_FULL);
        response->set_equipped_count(static_cast<uint32_t>(equipped.size()));
        return grpc::Status::OK;
    }

    if (!ResonanceManager::Instance().IsUnlocked(steam_id, resonance_id))
    {
        response->set_error_code(ErrorCode::RESONANCE_NOT_UNLOCKED);
        response->set_equipped_count(static_cast<uint32_t>(equipped.size()));
        return grpc::Status::OK;
    }

    // 同一 ID 或同一槽位先移除，保证重复装备幂等
    equipped.erase(std::remove_if(equipped.begin(), equipped.end(),
                                  [resonance_id, slot_index](const EquippedResonance& item) {
                                      return item.resonance_id == resonance_id || item.slot_index == slot_index;
                                  }),
                   equipped.end());

    if (equipped.size() >= ResonanceManager::Instance().MaxSlots())
    {
        response->set_error_code(ErrorCode::RESONANCE_SLOT_FULL);
        response->set_equipped_count(static_cast<uint32_t>(equipped.size()));
        return grpc::Status::OK;
    }

    EquippedResonance record;
    record.resonance_id = resonance_id;
    record.slot_index = slot_index;
    record.priority = request->priority();
    equipped.push_back(record);

    if (!ResonanceManager::Instance().SaveEquipped(steam_id, equipped))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 装备变化后刷新常驻增益
    const ResonanceProfile profile = BuildProfile(context, steam_id, {}, 1);
    const float bonus = ResonanceManager::Instance().CalculatePermanentBonus(profile, equipped);
    ResonanceManager::Instance().RefreshPermanentBuff(steam_id, bonus);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_equipped_count(static_cast<uint32_t>(equipped.size()));
    return grpc::Status::OK;
}

grpc::Status SkillResonanceServiceImpl::GetResonanceCodex(
    grpc::ServerContext* context,
    const ::SkillResonanceService::GetResonanceCodexRequest* request,
    ::SkillResonanceService::GetResonanceCodexResponse* response)
{
    const uint64_t steam_id = request->steam_id();

    LOG_INFO("GetResonanceCodex request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& record : ResonanceManager::Instance().GetCodex(steam_id))
    {
        auto* entry = response->add_entries();
        entry->set_codex_id(record.codex_id);
        entry->set_resonance_level(record.resonance_level);
        entry->set_unlocked(record.unlocked);
        entry->set_season_id(record.season_id);
        entry->set_unlock_time(record.unlock_time);
        for (const auto& tag : record.tags)
        {
            entry->add_skill_tag_set(tag);
        }
    }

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
