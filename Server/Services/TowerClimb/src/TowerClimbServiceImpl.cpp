#include "TowerClimbServiceImpl.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/TimeUtil.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/RedisPool.h"
#include "../../../Common/include/SeasonReset.h"
#include "../../../Common/include/SteamIdentity.h"

#include <chrono>
#include <cstring>

namespace
{
    // 与 GenerateFloor 下发的种子保持同一算法，用于校验客户端回传
    uint32_t FloorSeed(uint32_t floor_number)
    {
        return floor_number * 2654435761u;
    }

    std::string LayoutKey(uint64_t steam_id, uint32_t floor_number)
    {
        return "tower:layout:" + std::to_string(steam_id) + ":" + std::to_string(floor_number);
    }
} // namespace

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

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

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    auto floor_type = TowerGenerator::Instance().GetFloorType(floor_number);
    response->set_error_code(ErrorCode::SUCCESS);
    response->set_floor_type(static_cast<uint32_t>(floor_type));
    response->set_exp_reward(100 * floor_number);
    response->set_gold_reward(50 * floor_number);
    response->set_item_drop_chance(floor_type == FloorType::Boss ? 100 : (floor_type == FloorType::Elite ? 50 : 20));

    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::ReportFloorLayout(
    grpc::ServerContext* context,
    const ::TowerClimbService::ReportFloorLayoutRequest* request,
    ::TowerClimbService::ReportFloorLayoutResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t floor_number = request->floor_number();

    LOG_INFO("ReportFloorLayout request: steam_id={}, floor={}, seed={}", steam_id, floor_number,
             request->floor_seed());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (floor_number == 0 || request->layout_digest().empty())
    {
        response->set_error_code(ErrorCode::COMBAT_PARAM_MISMATCH);
        return grpc::Status::OK;
    }

    // 种子必须与 GenerateFloor 下发的确定性种子一致，否则说明参数已被篡改或已过期
    if (request->floor_seed() != FloorSeed(floor_number))
    {
        LOG_WARN("布局登记种子不一致: steam_id={} floor={} client_seed={} expected={}", steam_id,
                 floor_number, request->floor_seed(), FloorSeed(floor_number));
        response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
        return grpc::Status::OK;
    }

    // 只允许登记“下一层”及以内的布局，避免客户端跳层
    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    const uint32_t highest = progress ? progress->highest_floor : 0;
    if (floor_number > highest + 1)
    {
        response->set_error_code(ErrorCode::FLOOR_NOT_UNLOCKED);
        return grpc::Status::OK;
    }

    // 服务端不保存布局明细，只保存摘要用于结算比对；30 分钟有效
    if (RedisPool::Instance().IsInitialized())
    {
        RedisPool::Instance().Set(LayoutKey(steam_id, floor_number), request->layout_digest(),
                                  std::chrono::seconds(1800));
    }

    response->set_error_code(ErrorCode::SUCCESS);
    return grpc::Status::OK;
}

grpc::Status TowerClimbServiceImpl::ResetSeasonProgress(
    grpc::ServerContext* context,
    const ::TowerClimbService::ResetSeasonProgressRequest* request,
    ::TowerClimbService::ResetSeasonProgressResponse* response)
{
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = request->season_id();
    const uint32_t step = request->step();

    LOG_INFO("ResetSeasonProgress request: steam_id={}, season_id={}, step={}", steam_id, season_id, step);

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

    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    if (!progress)
    {
        // 没有进度记录等价于已重置，不需要补插行
        SeasonReset::Finish(steam_id, season_id, step, "no_progress=1");
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_reset_state(1);
        return grpc::Status::OK;
    }

    // highest_floor 是全时段最好成绩，赛季重置只清当前进度与未完成标记
    const bool already_reset = progress->current_floor <= 1 && !progress->in_progress;
    if (!already_reset)
    {
        progress->current_floor = 1;
        progress->in_progress = false;
        progress->last_save_time = GetCurrentTimestamp();
    }

    if (!TowerProgressManager::Instance().SaveProgress(*progress))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    SeasonReset::Finish(steam_id, season_id, step, already_reset ? "noop=1" : "reset=1");

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_reset_state(already_reset ? 1 : 0);
    return grpc::Status::OK;
}