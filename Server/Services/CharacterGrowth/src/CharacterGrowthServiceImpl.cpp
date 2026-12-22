#include "CharacterGrowthServiceImpl.h"
#include "CharacterGrowthHandler.h"
#include "LevelManager.h"
#include "AttributeManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"

#include <vector>

CharacterGrowthServiceImpl::CharacterGrowthServiceImpl()
{
}

CharacterGrowthServiceImpl::CharacterGrowthServiceImpl(
    std::shared_ptr<IBreakthroughRepository> breakthrough_repository,
    std::shared_ptr<IItemConsumer> item_consumer)
    : breakthrough_repository_(std::move(breakthrough_repository)),
      item_consumer_(std::move(item_consumer))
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
    if (!breakthrough_repository_ || !item_consumer_)
    {
        LOG_ERROR("Breakthrough unavailable: dependencies not wired");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    if (!ValidateRequest(request->steam_id()) || request->current_level() == 0 ||
        request->idempotency_key().empty() || request->idempotency_key().size() > 96)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const BreakthroughRecord record = breakthrough_repository_->Get(request->steam_id());
    // 同一幂等键重放：直接返回首次结果，不再校验节点与材料
    if (!record.idempotency_key.empty() && record.idempotency_key == request->idempotency_key())
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_new_level(record.base_level);
        response->set_breakthrough_count(record.count);
        response->set_replayed(true);
        return grpc::Status::OK;
    }

    if (record.count >= BREAKTHROUGH_MAX_COUNT)
    {
        response->set_error_code(ErrorCode::BREAKTHROUGH_LIMIT_REACHED);
        response->set_breakthrough_count(record.count);
        return grpc::Status::OK;
    }

    const uint32_t expected_count = record.count;
    const uint32_t node = BREAKTHROUGH_NODES[expected_count];
    const uint32_t next_level = node + BREAKTHROUGH_LEVEL_STEP;
    if (request->current_level() != node ||
        (request->target_level() != 0 && request->target_level() != next_level))
    {
        LOG_WARN("Breakthrough level mismatch: steam_id={}, current={}, target={}, expect_node={}",
                 request->steam_id(), request->current_level(), request->target_level(), node);
        response->set_error_code(ErrorCode::BREAKTHROUGH_LEVEL_MISMATCH);
        response->set_new_level(request->current_level());
        response->set_breakthrough_count(record.count);
        return grpc::Status::OK;
    }

    const uint32_t required = BREAKTHROUGH_COSTS[expected_count];
    if (request->material_item_ids_size() != static_cast<int>(required))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 材料扣减走 8004 ConsumeItems（reason=BREAKTHROUGH），幂等键加前缀避免与其他操作串号
    std::vector<ConsumeLine> lines;
    for (const auto item_id : request->material_item_ids())
    {
        lines.push_back(ConsumeLine{item_id, 1});
    }
    std::string detail;
    const int32_t consume_error = item_consumer_->Consume(
        request->steam_id(), lines, 1 /*CONSUME_REASON_BREAKTHROUGH*/,
        "breakthrough:" + request->idempotency_key(), &detail);

    BreakthroughApplyResult applied;
    if (consume_error == 0)
    {
        BreakthroughApply apply;
        apply.steam_id = request->steam_id();
        apply.expected_count = expected_count;
        apply.new_level = next_level;
        apply.idempotency_key = request->idempotency_key();
        applied = breakthrough_repository_->Apply(apply);
        if (applied.error_code != 0)
        {
            response->set_error_code(applied.error_code);
            response->set_breakthrough_count(applied.record.count);
            return grpc::Status::OK;
        }
    }

    const uint32_t count = consume_error == 0 ? applied.record.count : expected_count;
    const uint32_t new_level = consume_error == 0 ? next_level : request->current_level();

    response->set_error_code(consume_error == 0 ? ErrorCode::SUCCESS : consume_error);
    response->set_new_level(new_level);
    response->set_breakthrough_count(count);
    response->set_replayed(consume_error == 0 && applied.replayed);

    // 内存侧玩家数据同步（MySQL 侧以 player_breakthrough 为准）
    if (consume_error == 0)
    {
        auto player = CharacterGrowthHandler::Instance().GetPlayerData(request->steam_id());
        if (player)
        {
            player->base_level = new_level;
            CharacterGrowthHandler::Instance().SavePlayerData(*player);
        }
    }

    LOG_INFO("Breakthrough: steam_id={}, node={}, new_level={}, count={}, cap={}, error={}, "
             "replayed={}, detail={}",
             request->steam_id(), node, new_level, count, BreakthroughLevelCap(count),
             response->error_code(), response->replayed(), detail);
    return grpc::Status::OK;
}
