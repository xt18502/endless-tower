#include "TowerClimbServiceImpl.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/TimeUtil.h"
#include "../../../Common/include/ErrorCode.h"

TowerClimbServiceImpl::TowerClimbServiceImpl()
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
    response->set_floor_seed(floor_number * 2654435761u);
    response->set_room_count(floor_layout.room_count);
    response->set_difficulty(floor_layout.difficulty);
    response->set_recommended_power(floor_layout.recommended_power);
    response->set_pcg_version(request->pcg_version());

    for (uint32_t monster_id : floor_layout.monster_ids)
    {
        response->add_monster_pool(monster_id);
    }

    for (uint32_t item_id : floor_layout.item_ids)
    {
        response->add_item_pool(item_id);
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
    const std::string& settlement_id = request->settlement_id();

    LOG_INFO("CompleteFloor request: steam_id={}, floor={}, settlement_id={}",
             steam_id, floor_number, settlement_id);

    // 凭据链路：没有战斗结算凭据一律拒绝推进
    if (settlement_id.empty())
    {
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    TowerProgressManager::Instance().UpdateCurrentFloor(steam_id, floor_number + 1);
    TowerProgressManager::Instance().UpdateHighestFloor(steam_id, floor_number);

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