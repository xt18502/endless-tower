#include "SkillSystemServiceImpl.h"
#include "SkillManager.h"
#include "SkillProficiencyManager.h"
#include "StageLockProvider.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/ConfigManager.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/IdempotencyStore.h"
#include "../../../Common/include/SeasonReset.h"
#include "../../../Common/include/SteamIdentity.h"
#include "../../../Common/include/TimeUtil.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <sstream>
#include <vector>

namespace
{
    constexpr uint32_t kDefaultUpgradeTtlSeconds = 7 * 24 * 3600;

    // 升级幂等键：契约里没有请求号，用 (steam_id, skill_id, current_level) 作为业务指纹，
    // 客户端重试同一请求时三元组一致；升级到下一级后 current_level 变化，不会误命中。
    std::string UpgradeKey(uint64_t steam_id, uint32_t skill_id, uint32_t current_level)
    {
        return "skill:upgrade:" + std::to_string(steam_id) + ":" + std::to_string(skill_id) + ":" +
               std::to_string(current_level);
    }

    uint32_t UpgradeTtlSeconds()
    {
        return ConfigManager::Instance().GetUint32("skill_system", "upgrade_idempotency_ttl_seconds",
                                                   kDefaultUpgradeTtlSeconds);
    }
} // namespace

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (skill_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const auto skill_data = SkillManager::Instance().GetSkillData(skill_id);
    const auto player_skill = SkillManager::Instance().GetPlayerSkill(steam_id, skill_id);
    if (!skill_data || !player_skill)
    {
        // 技能不存在或玩家未拥有
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    if (!equip)
    {
        // 卸下：未装备时也视为成功，天然幂等
        response->set_error_code(SkillManager::Instance().UnequipSkill(steam_id, skill_id)
                                     ? ErrorCode::SUCCESS
                                     : ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (!SkillManager::Instance().CanEquipSkill(steam_id, slot_index))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 阶段锁：塔层进度未接入前由默认 provider 放行，接口已预留
    const auto stage_lock = GetStageLockProvider();
    if (stage_lock && !stage_lock->IsSkillUnlocked(steam_id, *skill_data))
    {
        response->set_error_code(ErrorCode::FAILED);
        return grpc::Status::OK;
    }

    response->set_error_code(SkillManager::Instance().EquipSkill(steam_id, skill_id, slot_index)
                                 ? ErrorCode::SUCCESS
                                 : ErrorCode::DATABASE_ERROR);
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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (skill_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 同一个 (steam_id, skill_id, current_level) 只结算一次，并发同键请求串行化
    const std::string idem_key = UpgradeKey(steam_id, skill_id, request->current_level());
    auto lock = IdempotencyStore::LockKey(idem_key);
    std::string cached;
    if (IdempotencyStore::Lookup(idem_key, cached))
    {
        try
        {
            const auto record = nlohmann::json::parse(cached);
            response->set_error_code(ErrorCode::SUCCESS);
            response->set_new_level(record.value("new_level", 1u));
            LOG_INFO("UpgradeSkill 幂等命中: steam_id={} key={}", steam_id, idem_key);
            return grpc::Status::OK;
        }
        catch (const std::exception&)
        {
            // 坏数据按未命中继续处理
        }
    }

    const auto skill_data = SkillManager::Instance().GetSkillData(skill_id);
    const auto player_skill = SkillManager::Instance().GetPlayerSkill(steam_id, skill_id);
    if (!skill_data || !player_skill)
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        response->set_new_level(player_skill ? player_skill->level : 0);
        return grpc::Status::OK;
    }

    // 阶段锁：塔层进度未接入前由默认 provider 放行
    const auto stage_lock = GetStageLockProvider();
    if (stage_lock && !stage_lock->IsSkillUnlocked(steam_id, *skill_data))
    {
        response->set_error_code(ErrorCode::FAILED);
        response->set_new_level(player_skill->level);
        return grpc::Status::OK;
    }

    if (player_skill->level >= skill_data->max_level)
    {
        response->set_error_code(ErrorCode::FAILED);
        response->set_new_level(skill_data->max_level);
        return grpc::Status::OK;
    }

    if (request->current_level() != player_skill->level)
    {
        // 客户端等级与服务端不一致：返回当前等级让客户端刷新，不做升级
        response->set_error_code(ErrorCode::FAILED);
        response->set_new_level(player_skill->level);
        return grpc::Status::OK;
    }

    const uint32_t new_level = player_skill->level + 1;
    player_skill->level = new_level;

    if (!SkillManager::Instance().SavePlayerSkill(*player_skill))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        response->set_new_level(player_skill->level - 1);
        return grpc::Status::OK;
    }

    nlohmann::json record;
    record["new_level"] = new_level;
    IdempotencyStore::Save(idem_key, record.dump(), UpgradeTtlSeconds());

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_new_level(new_level);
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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (skill_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 熟练度必须挂在已拥有的技能上；技能数据不存在或未拥有都不允许写入
    if (!SkillManager::Instance().GetSkillData(skill_id)
        || !SkillManager::Instance().GetPlayerSkill(steam_id, skill_id))
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    if (exp > 0 && !SkillProficiencyManager::Instance().AddProficiencyExp(steam_id, skill_id, exp))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    auto proficiency = SkillProficiencyManager::Instance().GetProficiency(steam_id, skill_id);
    if (!proficiency)
    {
        // exp=0 且没有熟练度记录：按 1 级 0 经验返回，不落库
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_proficiency_level(1);
        response->set_current_exp(0);
        return grpc::Status::OK;
    }

    // player_skills.proficiency 是冗余展示列，实时同步成熟练度等级，
    // 保证 GetPlayerSkills 不依赖联表也能返回一致数据
    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (conn)
    {
        const std::string sql = "UPDATE player_skills SET proficiency=" +
                                std::to_string(proficiency->proficiency_level) + " WHERE steam_id=" +
                                std::to_string(steam_id) + " AND skill_id=" + std::to_string(skill_id);
        conn->Execute(sql);
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_proficiency_level(proficiency->proficiency_level);
    response->set_current_exp(proficiency->current_exp);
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

grpc::Status SkillSystemServiceImpl::GetSkillTags(
    grpc::ServerContext* context,
    const ::SkillSystemService::GetSkillTagsRequest* request,
    ::SkillSystemService::GetSkillTagsResponse* response)
{
    const uint64_t steam_id = request->steam_id();

    LOG_INFO("GetSkillTags request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string sql = "SELECT skill_id FROM player_skills WHERE steam_id=" +
                            std::to_string(steam_id) + " AND is_equipped=1 ORDER BY slot_index, skill_id";
    if (!conn->Query(sql))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    std::vector<uint32_t> equipped;
    while (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        if (row && row[0]) equipped.push_back(static_cast<uint32_t>(std::strtoul(row[0], nullptr, 10)));
    }
    conn->FreeResult();

    // 技能标签是配置数据（skill_system.skill_tags），表结构里没有标签列，也不擅自改 schema
    const Json tag_config = ConfigManager::Instance().GetJson("skill_system", "skill_tags");
    std::set<std::string> unique;
    if (tag_config.is_object())
    {
        for (uint32_t skill_id : equipped)
        {
            const auto it = tag_config.find(std::to_string(skill_id));
            if (it == tag_config.end() || !it->is_array()) continue;
            for (const auto& tag : *it)
            {
                if (tag.is_string() && !tag.get<std::string>().empty())
                {
                    unique.insert(tag.get<std::string>());
                }
            }
        }
    }

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& tag : unique)
    {
        response->add_equipped_tags(tag);
    }
    return grpc::Status::OK;
}

grpc::Status SkillSystemServiceImpl::ResetSeasonSkills(
    grpc::ServerContext* context,
    const ::SkillSystemService::ResetSeasonSkillsRequest* request,
    ::SkillSystemService::ResetSeasonSkillsResponse* response)
{
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = request->season_id();
    const uint32_t step = request->step();

    LOG_INFO("ResetSeasonSkills request: steam_id={}, season_id={}, step={}", steam_id, season_id, step);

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

    // 赛季专属技能清单来自配置：表结构没有“是否赛季技能”列，不擅自改 schema
    const Json configured = ConfigManager::Instance().GetJson("skill_system", "season_skill_ids");
    std::ostringstream id_list;
    uint32_t count = 0;
    if (configured.is_array())
    {
        for (const auto& value : configured)
        {
            if (!value.is_number_unsigned() && !value.is_number_integer()) continue;
            const uint32_t skill_id = value.get<uint32_t>();
            if (skill_id == 0) continue;
            if (count++ > 0) id_list << ',';
            id_list << skill_id;
        }
    }

    if (count > 0)
    {
        DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
        if (!conn)
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }

        const std::string steam = std::to_string(steam_id);
        const uint64_t now = TimeUtil::NowSeconds();
        const std::string skills_sql =
            "UPDATE player_skills SET level=1, proficiency=0, is_equipped=0, slot_index=0 WHERE steam_id=" +
            steam + " AND skill_id IN (" + id_list.str() + ")";
        if (!conn->Execute(skills_sql))
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }

        // 只重置赛季技能的熟练度加成；常驻技能熟练度按需求说明保留
        const std::string proficiency_sql =
            "UPDATE player_proficiency SET proficiency_level=1, current_exp=0, mastery_unlocked=0, "
            "last_update_time=" + std::to_string(now) + " WHERE steam_id=" + steam +
            " AND skill_id IN (" + id_list.str() + ")";
        if (!conn->Execute(proficiency_sql))
        {
            response->set_error_code(ErrorCode::DATABASE_ERROR);
            return grpc::Status::OK;
        }
    }

    SeasonReset::Finish(steam_id, season_id, step, "season_skills=" + std::to_string(count));

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_reset_state(0);
    return grpc::Status::OK;
}