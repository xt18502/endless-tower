#include "TowerClimbServiceImpl.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/CommonDef.h"

TowerClimbServiceImpl::TowerClimbServiceImpl(std::shared_ptr<IMatchmakingRepository> repository)
    : repository_(std::move(repository))
{
}

TowerClimbServiceImpl::~TowerClimbServiceImpl()
{
}

grpc::Status TowerClimbServiceImpl::GetTowerProgress(
    grpc::ServerContext* context,
    const ::TowerClimbService::GetTowerProgressRequest* request,
    ::TowerClimbService::GetTowerProgressResponse* response)
{
    uint64_t steam_id = request->steam_id();

    LOG_INFO("GetTowerProgress request: steam_id={}", steam_id);

    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    if (!progress)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_current_floor(progress->current_floor);
    response->set_highest_floor(progress->highest_floor);
    response->set_total_play_time(progress->total_play_time);
    response->set_total_defeats(progress->total_defeats);
    response->set_in_progress(progress->in_progress);

    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::GenerateFloor(
    grpc::ServerContext* context,
    const ::TowerClimbService::GenerateFloorRequest* request,
    ::TowerClimbService::GenerateFloorResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t floor_number = request->floor_number();

    LOG_INFO("GenerateFloor request: steam_id={}, floor={}", steam_id, floor_number);

    std::vector<std::string> player_tags;
    for (int i = 0; i < request->player_tags_size(); ++i)
    {
        player_tags.push_back(request->player_tags(i));
    }

    auto floor_layout = TowerGenerator::Instance().GenerateFloor(floor_number, player_tags);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_floor_number(floor_layout.floor_number);
    response->set_floor_type(static_cast<uint32_t>(floor_layout.type));
    response->set_room_count(floor_layout.room_count);
    response->set_difficulty(floor_layout.difficulty);
    response->set_recommended_power(floor_layout.recommended_power);

    for (uint32_t monster_id : floor_layout.monster_ids)
    {
        response->add_monster_ids(monster_id);
    }

    for (uint32_t item_id : floor_layout.item_ids)
    {
        response->add_item_ids(item_id);
    }

    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::CompleteFloor(
    grpc::ServerContext* context,
    const ::TowerClimbService::CompleteFloorRequest* request,
    ::TowerClimbService::CompleteFloorResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t floor_number = request->floor_number();
    bool victory = request->victory();

    LOG_INFO("CompleteFloor request: steam_id={}, floor={}, victory={}", steam_id, floor_number, victory);

    if (victory)
    {
        TowerProgressManager::Instance().UpdateCurrentFloor(steam_id, floor_number + 1);
        TowerProgressManager::Instance().UpdateHighestFloor(steam_id, floor_number);
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_new_floor(floor_number + 1);
    response->set_exp_gained(100 * floor_number);
    response->set_items_gained_count(3);

    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::SaveProgress(
    grpc::ServerContext* context,
    const ::TowerClimbService::SaveProgressRequest* request,
    ::TowerClimbService::SaveProgressResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t current_floor = request->current_floor();

    LOG_INFO("SaveProgress request: steam_id={}, floor={}", steam_id, current_floor);

    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    if (progress)
    {
        progress->current_floor = current_floor;
        progress->last_save_time = GetCurrentTimestamp();
        progress->in_progress = true;

        if (TowerProgressManager::Instance().SaveProgress(*progress))
        {
            response->set_error_code(ErrorCode::SUCCESS);
            return grpc::Status::OK;
        }
    }

    response->set_error_code(ErrorCode::FAILED);
    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::GetFloorReward(
    grpc::ServerContext* context,
    const ::TowerClimbService::GetFloorRewardRequest* request,
    ::TowerClimbService::GetFloorRewardResponse* response)
{
    uint64_t steam_id = request->steam_id();
    uint32_t floor_number = request->floor_number();

    LOG_INFO("GetFloorReward request: steam_id={}, floor={}", steam_id, floor_number);

    auto floor_type = TowerGenerator::Instance().GetFloorType(floor_number);
    response->set_error_code(ErrorCode::SUCCESS);
    response->set_floor_type(static_cast<uint32_t>(floor_type));
    response->set_exp_reward(100 * floor_number);
    response->set_gold_reward(50 * floor_number);
    response->set_item_drop_chance(floor_type == FloorType::Boss ? 100 : (floor_type == FloorType::Elite ? 50 : 20));

    return grpc::Status::OK;
}




grpc::Status TowerClimbServiceImpl::BlockPlayer(
    grpc::ServerContext* context,
    const ::TowerClimbService::BlockPlayerRequest* request,
    ::TowerClimbService::BlockPlayerResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || request->target_steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const BlockResult result =
        repository_->Block(request->steam_id(), request->target_steam_id(), request->reason());
    response->set_error_code(result.error_code);
    if (result.error_code == 0)
    {
        auto* entry = response->mutable_entry();
        entry->set_owner_steam_id(result.entry.owner_steam_id);
        entry->set_blocked_steam_id(result.entry.blocked_steam_id);
        entry->set_reason(result.entry.reason);
        entry->set_created_at(result.entry.created_at);
    }

    LOG_INFO("BlockPlayer: steam_id={}, target={}, error={}", request->steam_id(),
             request->target_steam_id(), result.error_code);
    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::UnblockPlayer(
    grpc::ServerContext* context,
    const ::TowerClimbService::UnblockPlayerRequest* request,
    ::TowerClimbService::UnblockPlayerResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || request->target_steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const UnblockResult result =
        repository_->Unblock(request->steam_id(), request->target_steam_id());
    response->set_error_code(result.error_code);

    LOG_INFO("UnblockPlayer: steam_id={}, target={}, removed={}, error={}", request->steam_id(),
             request->target_steam_id(), result.removed, result.error_code);
    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::GetBlocklist(
    grpc::ServerContext* context,
    const ::TowerClimbService::GetBlocklistRequest* request,
    ::TowerClimbService::GetBlocklistResponse* response)
{
    (void)context;
    if (request->steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const std::vector<BlockRecord> records = repository_->GetBlocklist(request->steam_id());
    response->set_error_code(0);
    for (const auto& record : records)
    {
        auto* entry = response->add_entries();
        entry->set_owner_steam_id(record.owner_steam_id);
        entry->set_blocked_steam_id(record.blocked_steam_id);
        entry->set_reason(record.reason);
        entry->set_created_at(record.created_at);
    }

    LOG_INFO("GetBlocklist: steam_id={}, entries={}", request->steam_id(), records.size());
    return grpc::Status::OK;
}
