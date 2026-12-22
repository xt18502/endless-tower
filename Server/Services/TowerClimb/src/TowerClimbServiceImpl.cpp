#include "TowerClimbServiceImpl.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/CommonDef.h"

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
grpc::Status TowerClimbServiceImpl::CreateMatchTicket(
    grpc::ServerContext* context,
    const ::TowerClimbService::CreateMatchTicketRequest* request,
    ::TowerClimbService::CreateMatchTicketResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 4 人匹配排队)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("TowerClimbService.CreateMatchTicket is registered but not implemented yet (V2 4 人匹配排队)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: TowerClimbService.CreateMatchTicket");
}

grpc::Status TowerClimbServiceImpl::CancelMatchTicket(
    grpc::ServerContext* context,
    const ::TowerClimbService::CancelMatchTicketRequest* request,
    ::TowerClimbService::CancelMatchTicketResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 取消匹配)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("TowerClimbService.CancelMatchTicket is registered but not implemented yet (V2 取消匹配)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: TowerClimbService.CancelMatchTicket");
}

grpc::Status TowerClimbServiceImpl::GetMatchStatus(
    grpc::ServerContext* context,
    const ::TowerClimbService::GetMatchStatusRequest* request,
    ::TowerClimbService::GetMatchStatusResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 匹配状态查询)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("TowerClimbService.GetMatchStatus is registered but not implemented yet (V2 匹配状态查询)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: TowerClimbService.GetMatchStatus");
}

grpc::Status TowerClimbServiceImpl::ConfirmMatchFound(
    grpc::ServerContext* context,
    const ::TowerClimbService::ConfirmMatchFoundRequest* request,
    ::TowerClimbService::ConfirmMatchFoundResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 确认匹配结果)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("TowerClimbService.ConfirmMatchFound is registered but not implemented yet (V2 确认匹配结果)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: TowerClimbService.ConfirmMatchFound");
}

grpc::Status TowerClimbServiceImpl::BlockPlayer(
    grpc::ServerContext* context,
    const ::TowerClimbService::BlockPlayerRequest* request,
    ::TowerClimbService::BlockPlayerResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 拉黑)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("TowerClimbService.BlockPlayer is registered but not implemented yet (V2 拉黑)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: TowerClimbService.BlockPlayer");
}

grpc::Status TowerClimbServiceImpl::UnblockPlayer(
    grpc::ServerContext* context,
    const ::TowerClimbService::UnblockPlayerRequest* request,
    ::TowerClimbService::UnblockPlayerResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 取消拉黑)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("TowerClimbService.UnblockPlayer is registered but not implemented yet (V2 取消拉黑)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: TowerClimbService.UnblockPlayer");
}

grpc::Status TowerClimbServiceImpl::GetBlocklist(
    grpc::ServerContext* context,
    const ::TowerClimbService::GetBlocklistRequest* request,
    ::TowerClimbService::GetBlocklistResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 拉黑列表)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("TowerClimbService.GetBlocklist is registered but not implemented yet (V2 拉黑列表)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: TowerClimbService.GetBlocklist");
}
