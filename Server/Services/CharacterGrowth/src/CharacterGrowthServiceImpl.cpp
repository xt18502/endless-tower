#include "CharacterGrowthServiceImpl.h"
#include "CharacterGrowthHandler.h"
#include "LevelManager.h"
#include "AttributeManager.h"
#include "../../../Common/include/ConfigManager.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/RedisPool.h"
#include "../../../Common/include/SeasonReset.h"
#include "../../../Common/include/SteamIdentity.h"
#include "../../../Common/include/TimeUtil.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <unordered_map>

namespace
{
    constexpr uint32_t kDefaultLevelUpTtlSeconds = 7 * 24 * 3600;

    // 幂等兜底：Redis 不可用时用进程内表（单实例开发环境足够；多实例必须依赖 Redis）
    std::mutex g_idempotency_mutex;
    std::unordered_map<std::string, std::string> g_idempotency_memory;

    std::string LevelUpKey(uint64_t steam_id, uint64_t current_exp, uint64_t add_exp)
    {
        // 契约里 LevelUpRequest 没有请求号，用 (steam_id, current_exp, add_exp) 作为业务指纹：
        // 客户端重试同一请求时三元组一致，天然命中；不同进度的两次升级不会相互覆盖。
        return "levelup:" + std::to_string(steam_id) + ":" + std::to_string(current_exp) + ":" +
               std::to_string(add_exp);
    }

    bool LookupLevelUp(const std::string& key, std::string& payload)
    {
        if (RedisPool::Instance().IsInitialized())
        {
            try
            {
                auto cached = RedisPool::Instance().Get(key);
                if (cached.has_value())
                {
                    payload = *cached;
                    return true;
                }
                return false;
            }
            catch (const std::exception& e)
            {
                LOG_WARN("升级幂等查询失败，降级到进程内表: {}", e.what());
            }
        }

        std::lock_guard<std::mutex> lock(g_idempotency_mutex);
        const auto it = g_idempotency_memory.find(key);
        if (it == g_idempotency_memory.end())
        {
            return false;
        }
        payload = it->second;
        return true;
    }

    void SaveLevelUp(const std::string& key, const std::string& payload)
    {
        const uint32_t ttl = ConfigManager::Instance().GetUint32(
            "character_growth", "levelup_idempotency_ttl_seconds", kDefaultLevelUpTtlSeconds);

        if (RedisPool::Instance().IsInitialized())
        {
            try
            {
                if (RedisPool::Instance().Set(key, payload, std::chrono::seconds(ttl)))
                {
                    return;
                }
            }
            catch (const std::exception& e)
            {
                LOG_WARN("升级幂等写入失败，降级到进程内表: {}", e.what());
            }
        }

        std::lock_guard<std::mutex> lock(g_idempotency_mutex);
        g_idempotency_memory[key] = payload;
    }

    uint32_t ParsePreservationBonus(const std::string& payload)
    {
        constexpr const char* kPrefix = "bonus=";
        if (payload.rfind(kPrefix, 0) != 0)
        {
            return 0;
        }
        return static_cast<uint32_t>(std::strtoul(payload.c_str() + std::strlen(kPrefix), nullptr, 10));
    }
} // namespace

CharacterGrowthServiceImpl::CharacterGrowthServiceImpl()
{
}

CharacterGrowthServiceImpl::~CharacterGrowthServiceImpl()
{
}

grpc::Status CharacterGrowthServiceImpl::GetPlayerInfo(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::GetPlayerInfoRequest* request,
    ::CharacterGrowthService::GetPlayerInfoResponse* response)
{
    const uint64_t steam_id = request->steam_id();

    LOG_INFO("GetPlayerInfo request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (!ValidateRequest(steam_id))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, "Invalid steam_id");
    }

    // 契约没有建号接口：首次查询自动建档（1 级、0 属性点）
    auto player_data = CharacterGrowthHandler::Instance().EnsurePlayer(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status(grpc::StatusCode::UNAVAILABLE, "Player data unavailable");
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_steam_id(player_data->steam_id);
    response->set_base_level(player_data->base_level);
    response->set_season_level(player_data->season_level);
    response->set_available_points(player_data->available_points);
    response->set_strength(player_data->strength);
    response->set_agility(player_data->agility);
    response->set_intelligence(player_data->intelligence);
    response->set_constitution(player_data->constitution);

    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::LevelUp(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::LevelUpRequest* request,
    ::CharacterGrowthService::LevelUpResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint64_t current_exp = request->current_exp();
    const uint64_t add_exp = request->add_exp();

    LOG_INFO("LevelUp request: steam_id={}, current_exp={}, add_exp={}", steam_id, current_exp, add_exp);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (steam_id == 0 || add_exp > std::numeric_limits<uint64_t>::max() - current_exp)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 幂等：同一个 (steam_id, current_exp, add_exp) 只结算一次
    const std::string idem_key = LevelUpKey(steam_id, current_exp, add_exp);
    std::string cached;
    if (LookupLevelUp(idem_key, cached))
    {
        try
        {
            const auto record = nlohmann::json::parse(cached);
            response->set_error_code(ErrorCode::SUCCESS);
            response->set_new_level(record.value("new_level", 1u));
            response->set_points_gained(record.value("points_gained", 0u));
            LOG_INFO("LevelUp 幂等命中: steam_id={} key={}", steam_id, idem_key);
            return grpc::Status::OK;
        }
        catch (const std::exception&)
        {
            // 坏数据按未命中继续结算
        }
    }

    auto player_data = CharacterGrowthHandler::Instance().EnsurePlayer(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status(grpc::StatusCode::UNAVAILABLE, "Player data unavailable");
    }

    const uint32_t current_level = std::clamp<uint32_t>(player_data->base_level, 1,
                                                        LevelManager::Instance().GetMaxBaseLevel());
    const uint64_t total_exp = current_exp + add_exp;
    const uint32_t new_level = std::clamp<uint32_t>(
        LevelManager::Instance().CalculateLevelFromExp(total_exp), current_level,
        LevelManager::Instance().GetMaxBaseLevel());

    if (new_level <= current_level)
    {
        // 经验不足或已满级：不落库、不消耗，也不写幂等键（补足经验后可重试）
        response->set_error_code(ErrorCode::FAILED);
        response->set_new_level(current_level);
        response->set_points_gained(0);
        return grpc::Status::OK;
    }

    // 每级固定 5 点，100 级累计 495 点
    const uint32_t points_gained =
        (new_level - current_level) * LevelManager::Instance().GetPointsPerLevel();

    player_data->base_level = new_level;
    player_data->available_points += points_gained;
    player_data->last_update_time = TimeUtil::NowSeconds();

    if (!CharacterGrowthHandler::Instance().SavePlayerData(*player_data))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status(grpc::StatusCode::UNAVAILABLE, "Save player data failed");
    }

    nlohmann::json record;
    record["new_level"] = new_level;
    record["points_gained"] = points_gained;
    SaveLevelUp(idem_key, record.dump());

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_new_level(new_level);
    response->set_points_gained(points_gained);
    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::AllocateAttribute(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::AllocateAttributeRequest* request,
    ::CharacterGrowthService::AllocateAttributeResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const std::string& attribute_type = request->attribute_type();
    const uint32_t points = request->points();

    LOG_INFO("AllocateAttribute request: steam_id={}, type={}, points={}", steam_id, attribute_type, points);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (points == 0 || !AttributeManager::Instance().IsValidAttributeType(attribute_type))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 加点协议没有请求号，属于“增量操作”，不做去重；重复请求等价于玩家连续加点两次
    auto player_data = CharacterGrowthHandler::Instance().EnsurePlayer(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (player_data->available_points < points)
    {
        response->set_error_code(ErrorCode::FAILED);
        return grpc::Status::OK;
    }

    response->set_error_code(
        CharacterGrowthHandler::Instance().AllocateAttribute(steam_id, attribute_type, points)
            ? ErrorCode::SUCCESS
            : ErrorCode::DATABASE_ERROR);
    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::ResetAttribute(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::ResetAttributeRequest* request,
    ::CharacterGrowthService::ResetAttributeResponse* response)
{
    const uint64_t steam_id = request->steam_id();

    LOG_INFO("ResetAttribute request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (!ValidateRequest(steam_id))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    response->set_error_code(CharacterGrowthHandler::Instance().ResetAttribute(steam_id)
                                 ? ErrorCode::SUCCESS
                                 : ErrorCode::DATABASE_ERROR);
    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::GetSeasonInfo(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::GetSeasonInfoRequest* request,
    ::CharacterGrowthService::GetSeasonInfoResponse* response)
{
    const uint64_t steam_id = request->steam_id();

    LOG_INFO("GetSeasonInfo request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    auto player_data = CharacterGrowthHandler::Instance().EnsurePlayer(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status(grpc::StatusCode::UNAVAILABLE, "Player data unavailable");
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_season_level(player_data->season_level);
    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::ResetSeasonData(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::ResetSeasonDataRequest* request,
    ::CharacterGrowthService::ResetSeasonDataResponse* response)
{
    // 赛季重置只允许 SeasonService 以内部身份调用，玩家请求一律拒绝
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = request->season_id();
    const uint32_t step = request->step();

    LOG_INFO("ResetSeasonData request: steam_id={}, season_id={}, step={}", steam_id, season_id, step);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (season_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 幂等键 season:reset:{season_id}:{step}，玩家维度落在 Hash field 上
    auto guard = SeasonReset::Begin(steam_id, season_id, step);
    if (guard.already_done)
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_reset_state(1);
        response->set_level_preservation_bonus(ParsePreservationBonus(guard.result));
        return grpc::Status::OK;
    }

    // 赛季参与者在编排名单里，按需建档不会破坏语义（无记录时视为无数据可重置）
    auto player_data = CharacterGrowthHandler::Instance().GetPlayerData(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    // 等级保值：巅峰等级按 10% 转化为基础经验加成，上限 50%（文档 3.1.1 第 4 步）
    const uint32_t bonus = std::min<uint32_t>(50, player_data->season_level / 10);

    // 只清赛季维度数据：base_level 与已分配属性点属于常驻成长，必须保留
    const bool already_reset = player_data->season_level == 0;
    player_data->season_level = 0;
    player_data->last_update_time = TimeUtil::NowSeconds();

    if (!CharacterGrowthHandler::Instance().SavePlayerData(*player_data))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SeasonReset::Finish(steam_id, season_id, step,
                        "bonus=" + std::to_string(already_reset ? 0 : bonus));

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_reset_state(already_reset ? 1 : 0);
    response->set_level_preservation_bonus(already_reset ? 0 : bonus);
    return grpc::Status::OK;
}

bool CharacterGrowthServiceImpl::ValidateRequest(uint64_t steam_id)
{
    return steam_id > 0;
}
