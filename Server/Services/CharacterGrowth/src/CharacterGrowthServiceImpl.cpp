#include "CharacterGrowthServiceImpl.h"
#include "CharacterGrowthHandler.h"
#include "LevelManager.h"
#include "AttributeManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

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
grpc::Status CharacterGrowthServiceImpl::Breakthrough(
    grpc::ServerContext* context,
    const ::CharacterGrowthService::BreakthroughRequest* request,
    ::CharacterGrowthService::BreakthroughResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 突破)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("CharacterGrowthService.Breakthrough is registered but not implemented yet (V2 突破)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: CharacterGrowthService.Breakthrough");
}
