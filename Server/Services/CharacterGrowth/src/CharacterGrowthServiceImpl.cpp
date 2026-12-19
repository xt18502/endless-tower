#include "CharacterGrowthServiceImpl.h"
#include "CharacterGrowthHandler.h"
#include "LevelManager.h"
#include "AttributeManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/SeasonReset.h"
#include "../../../Common/include/SteamIdentity.h"
#include "../../../Common/include/TimeUtil.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace
{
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
    uint64_t steam_id = request->steam_id();

    LOG_INFO("GetPlayerInfo request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (!ValidateRequest(steam_id))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, "Invalid steam_id");
    }

    auto player_data = CharacterGrowthHandler::Instance().GetPlayerData(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status(grpc::StatusCode::NOT_FOUND, "Player not found");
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
    uint64_t steam_id = request->steam_id();
    uint64_t add_exp = request->add_exp();

    LOG_INFO("LevelUp request: steam_id={}, add_exp={}", steam_id, add_exp);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    auto player_data = CharacterGrowthHandler::Instance().GetPlayerData(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status(grpc::StatusCode::NOT_FOUND, "Player not found");
    }

    uint32_t current_level = player_data->base_level;
    uint64_t current_exp = request->current_exp();

    if (LevelManager::Instance().CanLevelUp(current_level, current_exp, add_exp))
    {
        uint32_t new_level = current_level + 1;
        player_data->base_level = new_level;
        player_data->available_points += LevelManager::Instance().GetAvailablePoints(new_level);

        CharacterGrowthHandler::Instance().SavePlayerData(*player_data);

        response->set_error_code(ErrorCode::SUCCESS);
        response->set_new_level(new_level);
        response->set_points_gained(LevelManager::Instance().GetAvailablePoints(new_level));
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
        response->set_new_level(current_level);
        response->set_points_gained(0);
    }

    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::AllocateAttribute(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::AllocateAttributeRequest* request,
    ::CharacterGrowthService::AllocateAttributeResponse* response)
{
    uint64_t steam_id = request->steam_id();
    const std::string& attribute_type = request->attribute_type();
    uint32_t points = request->points();

    LOG_INFO("AllocateAttribute request: steam_id={}, type={}, points={}", steam_id, attribute_type, points);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (!AttributeManager::Instance().IsValidAttributeType(attribute_type))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, "Invalid attribute type");
    }

    if (CharacterGrowthHandler::Instance().AllocateAttribute(steam_id, attribute_type, points))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::ResetAttribute(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::ResetAttributeRequest* request,
    ::CharacterGrowthService::ResetAttributeResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("ResetAttribute request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (CharacterGrowthHandler::Instance().ResetAttribute(steam_id))
    {
        response->set_error_code(ErrorCode::SUCCESS);
    }
    else
    {
        response->set_error_code(ErrorCode::FAILED);
    }

    return grpc::Status::OK;
}

grpc::Status CharacterGrowthServiceImpl::GetSeasonInfo(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::GetSeasonInfoRequest* request,
    ::CharacterGrowthService::GetSeasonInfoResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("GetSeasonInfo request: steam_id={}", steam_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    auto player_data = CharacterGrowthHandler::Instance().GetPlayerData(steam_id);
    if (!player_data)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status(grpc::StatusCode::NOT_FOUND, "Player not found");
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

bool CharacterGrowthServiceImpl::SavePlayerData(uint64_t steam_id, const std::string& data)
{
    return CharacterGrowthHandler::Instance().SavePlayerData(*(CharacterGrowthHandler::Instance().GetPlayerData(steam_id)));
}

std::string CharacterGrowthServiceImpl::GetDatabaseKey(uint64_t steam_id)
{
    return "player_character:" + std::to_string(steam_id);
}

std::string CharacterGrowthServiceImpl::GetCacheKey(uint64_t steam_id)
{
    return "cache:player_character:" + std::to_string(steam_id);
}