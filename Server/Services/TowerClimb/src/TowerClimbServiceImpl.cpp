#include "TowerClimbServiceImpl.h"
#include "TowerGenerator.h"
#include "TowerProgressManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/TimeUtil.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/ConfigManager.h"
#include "../../../Common/include/Codec.h"
#include "../../../Common/include/IdempotencyStore.h"
#include "../../../Common/include/RedisPool.h"
#include "../../../Common/include/SeasonReset.h"
#include "../../../Common/include/ServiceClient.h"
#include "../../../Common/include/SteamIdentity.h"

#include "character_growth.grpc.pb.h"
#include "item.grpc.pb.h"
#include "season.grpc.pb.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace
{
    constexpr uint32_t kDefaultLayoutTtlSeconds = 1800;
    constexpr uint32_t kDefaultSettlementTtlSeconds = 7 * 24 * 3600;

    std::string LayoutKey(uint64_t steam_id, uint32_t floor_number)
    {
        return "tower:layout:" + std::to_string(steam_id) + ":" + std::to_string(floor_number);
    }

    std::string ParamsKey(uint64_t steam_id, uint32_t floor_number)
    {
        return "tower:params:" + std::to_string(steam_id) + ":" + std::to_string(floor_number);
    }

    // 爬塔结算后上报赛季侧：爬塔榜（ZSet，分数=全时段最高层）+ 赛季积分（内部 RPC）
    void ReportSeasonProgress(uint64_t steam_id, uint32_t highest_floor, const std::string& settlement_id,
                              bool is_retry)
    {
        const uint32_t season_id =
            ConfigManager::Instance().GetUint32("season", "current_season_id", 1);

        if (RedisPool::Instance().IsInitialized())
        {
            RedisPool::Instance().ZAdd("leaderboard:tower:" + std::to_string(season_id),
                                       static_cast<double>(highest_floor), std::to_string(steam_id));
        }

        // 回溯挑战不产生赛季积分，避免刷分
        if (is_retry) return;

        const uint32_t points = ConfigManager::Instance().GetUint32("tower", "points_per_floor", 0);
        if (points == 0) return;

        auto client = ServiceClient::Instance().GetClient("SeasonService");
        if (!client)
        {
            LOG_WARN("SeasonService 通道不可用，跳过爬塔赛季积分: steam_id={}", steam_id);
            return;
        }

        grpc::ClientContext context;
        SteamIdentity::ApplyInternalMetadata(context, steam_id);
        context.set_deadline(std::chrono::system_clock::now() + std::chrono::milliseconds(1000));

        ::SeasonService::AddSeasonPointsRequest request;
        ::SeasonService::AddSeasonPointsResponse response;
        request.set_steam_id(steam_id);
        request.set_season_id(season_id);
        request.set_change_amount(static_cast<int32_t>(points));
        request.set_source_type("tower");
        request.set_source_ref("settle:" + settlement_id);

        const grpc::Status status =
            ::SeasonService::SeasonService::NewStub(client->GetChannel())
                ->AddSeasonPoints(&context, request, &response);
        if (!status.ok() || response.error_code() != ErrorCode::SUCCESS)
        {
            LOG_WARN("爬塔赛季积分上报失败: steam_id={} grpc={} code={}", steam_id,
                     static_cast<int>(status.error_code()), response.error_code());
        }
    }

    std::string SettlementKey(uint64_t steam_id, const std::string& settlement_id)
    {
        return "tower:settle:" + std::to_string(steam_id) + ":" + settlement_id;
    }

    uint32_t LayoutTtlSeconds()
    {
        return ConfigManager::Instance().GetUint32("tower", "layout_ttl_seconds", kDefaultLayoutTtlSeconds);
    }

    uint32_t SettlementTtlSeconds()
    {
        return ConfigManager::Instance().GetUint32("tower", "settlement_ttl_seconds",
                                                   kDefaultSettlementTtlSeconds);
    }

    // 参数摘要：客户端 BeginCombat 回传后可比对，防止参数被篡改
    std::string ParamsDigest(const ::TowerClimbService::GenerateFloorResponse& params)
    {
        std::ostringstream oss;
        oss << params.floor_number() << '|' << params.floor_seed() << '|' << params.pcg_version() << '|'
            << params.floor_type() << '|' << params.room_count() << '|' << params.monster_budget() << '|'
            << params.elite_count() << '|' << params.boss_id() << '|' << params.environment_id() << '|'
            << params.difficulty_delta() << '|';
        for (uint32_t monster : params.monster_pool()) oss << monster << ',';
        oss << '|';
        for (uint32_t item : params.item_pool()) oss << item << ',';
        return Codec::Sha256Hex(oss.str());
    }

    // 玩家等级从 CharacterGrowth 查；失败时降级为“等级=层数”（难度偏移 0），不阻塞爬塔
    bool FetchPlayerLevel(uint64_t steam_id, uint32_t& level)
    {
        auto client = ServiceClient::Instance().GetClient("CharacterGrowthService");
        if (!client)
        {
            return false;
        }

        grpc::ClientContext context;
        SteamIdentity::ApplyInternalMetadata(context, steam_id);
        context.set_deadline(std::chrono::system_clock::now() + std::chrono::milliseconds(2000));

        ::CharacterGrowthService::GetPlayerInfoRequest request;
        ::CharacterGrowthService::GetPlayerInfoResponse response;
        request.set_steam_id(steam_id);

        auto stub = ::CharacterGrowthService::CharacterGrowthService::NewStub(client->GetChannel());
        const grpc::Status status = stub->GetPlayerInfo(&context, request, &response);
        if (!status.ok() || response.error_code() != ErrorCode::SUCCESS || response.base_level() == 0)
        {
            LOG_WARN("查询角色等级失败: grpc={} code={}", static_cast<int>(status.error_code()),
                     response.error_code());
            return false;
        }

        level = response.base_level();
        return true;
    }

    struct SettlementGrant
    {
        bool ok = false;
        bool rpc_failed = false;  // ItemService 发奖失败（可用同一 settlement_id 重试）
        uint32_t item_count = 0;
        uint32_t gold = 0;
        uint32_t exp = 0;
    };

    constexpr uint32_t kDefaultSettlementRecordTtlSeconds = 1800;

    std::string SettlementRecordKey(const std::string& settlement_id)
    {
        return "tower:settlement:" + settlement_id;
    }

    // 消费 SubmitCombatResult 产出的结算单：校验归属/未消费后经 ItemService 发奖，
    // 发奖成功才置 consumed=true；失败保持未消费，客户端可用同一 settlement_id 重试。
    SettlementGrant ConsumeSettlement(uint64_t steam_id, uint32_t floor_number,
                                      const std::string& settlement_id)
    {
        SettlementGrant result;
        if (!RedisPool::Instance().IsInitialized())
        {
            return result;
        }

        auto raw = RedisPool::Instance().Get(SettlementRecordKey(settlement_id));
        if (!raw.has_value())
        {
            return result;
        }

        nlohmann::json record = nlohmann::json::parse(*raw, nullptr, false);
        if (record.is_discarded() || !record.is_object())
        {
            return result;
        }
        if (record.value("steam_id", std::string()) != std::to_string(steam_id) ||
            record.value("floor", 0u) != floor_number || record.value("consumed", false))
        {
            return result;
        }

        result.gold = record.value("gold", 0u);
        result.exp = record.value("exp", 0u);
        const std::vector<uint32_t> items = record.value("items", std::vector<uint32_t>{});

        // 回溯/非首通可能出现 0 奖励，此时无需调用 ItemService
        if (result.gold > 0 || !items.empty())
        {
            auto client = ServiceClient::Instance().GetClient("ItemService");
            if (!client)
            {
                return result;
            }

            grpc::ClientContext context;
            SteamIdentity::ApplyInternalMetadata(context, steam_id);
            context.set_deadline(std::chrono::system_clock::now() + std::chrono::milliseconds(5000));

            ::ItemService::GrantItemsRequest request;
            ::ItemService::GrantItemsResponse response;
            request.set_steam_id(steam_id);
            request.set_idempotency_key(settlement_id);
            request.set_source_type("爬塔");
            request.set_source_ref("tower:" + std::to_string(floor_number) + ":" + settlement_id);

            if (result.gold > 0)
            {
                auto* currency = request.add_currencies();
                currency->set_currency_type("gold");
                currency->set_amount(result.gold);
            }
            for (uint32_t item_id : items)
            {
                auto* item = request.add_items();
                item->set_item_id(item_id);
                item->set_count(1);
            }

            auto stub = ::ItemService::ItemService::NewStub(client->GetChannel());
            const grpc::Status status = stub->GrantItems(&context, request, &response);
            if (!status.ok() || response.error_code() != ErrorCode::SUCCESS)
            {
                LOG_ERROR("爬塔奖励发放失败: steam_id={} floor={} settlement_id={} grpc={} code={}",
                          steam_id, floor_number, settlement_id, static_cast<int>(status.error_code()),
                          response.error_code());
                result.rpc_failed = true;
                return result;
            }
        }

        record["consumed"] = true;
        record["consumed_at"] = TimeUtil::NowSeconds();
        const uint32_t ttl = ConfigManager::Instance().GetUint32(
            "combat", "settlement_ttl_seconds", kDefaultSettlementRecordTtlSeconds);
        RedisPool::Instance().Set(SettlementRecordKey(settlement_id), record.dump(),
                                  std::chrono::seconds(ttl));

        result.ok = true;
        result.item_count = static_cast<uint32_t>(items.size());
        return result;
    }

    // 结算单是否可消费：存在、归属一致、尚未消费。用于在任何写操作前快速返回 4010。
    bool CheckSettlementUsable(uint64_t steam_id, uint32_t floor_number,
                               const std::string& settlement_id)
    {
        if (!RedisPool::Instance().IsInitialized())
        {
            return false;
        }
        auto raw = RedisPool::Instance().Get(SettlementRecordKey(settlement_id));
        if (!raw.has_value())
        {
            return false;
        }
        const nlohmann::json record = nlohmann::json::parse(*raw, nullptr, false);
        if (record.is_discarded() || !record.is_object())
        {
            return false;
        }
        return record.value("steam_id", std::string()) == std::to_string(steam_id) &&
               record.value("floor", 0u) == floor_number && !record.value("consumed", false);
    }

    bool ReadReportedLayout(uint64_t steam_id, uint32_t floor_number, std::string& layout_digest)
    {
        if (!RedisPool::Instance().IsInitialized())
        {
            return false;
        }
        auto raw = RedisPool::Instance().Get(LayoutKey(steam_id, floor_number));
        if (!raw.has_value())
        {
            return false;
        }
        layout_digest = *raw;
        return true;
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
    uint32_t pcg_version = request->pcg_version();

    LOG_INFO("GenerateFloor request: steam_id={}, floor={}, pcg_version={}", steam_id, floor_number,
             pcg_version);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (floor_number == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    if (!progress)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 只允许生成“已通关层 + 1”及以内的层，避免客户端跳层
    if (floor_number > progress->highest_floor + 1)
    {
        response->set_error_code(ErrorCode::FLOOR_NOT_UNLOCKED);
        return grpc::Status::OK;
    }

    std::vector<std::string> player_tags;
    for (int i = 0; i < request->player_tags_size(); ++i)
    {
        player_tags.push_back(request->player_tags(i));
    }

    uint32_t player_level = floor_number;
    if (FetchPlayerLevel(steam_id, player_level) == false)
    {
        player_level = floor_number;
    }
    const int32_t difficulty_delta = TowerGenerator::CalculateDifficultyDelta(floor_number, player_level);

    auto layout = TowerGenerator::Instance().GenerateFloor(floor_number, player_tags, pcg_version);
    layout.difficulty = static_cast<uint32_t>(100 + difficulty_delta);
    layout.recommended_power = layout.difficulty * 100;

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_floor_number(layout.floor_number);
    response->set_floor_type(static_cast<uint32_t>(layout.type));
    response->set_floor_seed(TowerGenerator::FloorSeed(floor_number));
    response->set_room_count(layout.room_count);
    response->set_monster_budget(layout.monster_budget);
    response->set_elite_count(layout.elite_count);
    response->set_boss_id(layout.boss_id);
    response->set_difficulty(layout.difficulty);
    response->set_difficulty_delta(difficulty_delta);
    response->set_environment_id(layout.environment_id);
    response->set_recommended_power(layout.recommended_power);
    response->set_pcg_version(pcg_version);

    for (uint32_t monster_id : layout.monster_ids)
    {
        response->add_monster_pool(monster_id);
    }
    for (uint32_t item_id : layout.item_ids)
    {
        response->add_item_pool(item_id);
    }

    const std::string digest = ParamsDigest(*response);
    response->set_params_digest(digest);

    // 参数摘要保留 30 分钟，ReportFloorLayout / CompleteFloor 用它证明“先生成后结算”
    if (RedisPool::Instance().IsInitialized())
    {
        RedisPool::Instance().Set(ParamsKey(steam_id, floor_number), digest,
                                  std::chrono::seconds(LayoutTtlSeconds()));
    }

    LOG_INFO("GenerateFloor: steam_id={} floor={} delta={}% digest={}", steam_id, floor_number,
             difficulty_delta, digest);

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
    if (request->floor_seed() != TowerGenerator::FloorSeed(floor_number))
    {
        LOG_WARN("布局登记种子不一致: steam_id={} floor={} client_seed={} expected={}", steam_id,
                 floor_number, request->floor_seed(), TowerGenerator::FloorSeed(floor_number));
        response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
        return grpc::Status::OK;
    }

    // 必须先调用 GenerateFloor（参数摘要还在有效期内），否则视为参数过期
    std::string params_digest;
    if (RedisPool::Instance().IsInitialized())
    {
        auto cached = RedisPool::Instance().Get(ParamsKey(steam_id, floor_number));
        if (cached.has_value())
        {
            params_digest = *cached;
        }
    }
    if (params_digest.empty())
    {
        response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
        return grpc::Status::OK;
    }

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
        nlohmann::json record;
        record["layout_digest"] = request->layout_digest();
        record["params_digest"] = params_digest;
        record["reported_at"] = TimeUtil::NowSeconds();
        RedisPool::Instance().Set(LayoutKey(steam_id, floor_number), record.dump(),
                                  std::chrono::seconds(LayoutTtlSeconds()));
    }

    response->set_error_code(ErrorCode::SUCCESS);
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

    LOG_INFO("CompleteFloor request: steam_id={}, floor={}, settlement_id={}, retry={}", steam_id,
             floor_number, settlement_id, request->is_retry());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    // 凭据链路：没有战斗结算凭据一律拒绝推进
    if (settlement_id.empty() || floor_number == 0)
    {
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    // 同一个 settlement_id 只结算一次，并发同键请求串行化
    const std::string idem_key = SettlementKey(steam_id, settlement_id);
    auto lock = IdempotencyStore::LockKey(idem_key);
    std::string cached;
    if (IdempotencyStore::Lookup(idem_key, cached))
    {
        try
        {
            const auto record = nlohmann::json::parse(cached);
            // 幂等记录必须与本次层号一致，防止拿 1 层凭据重放到 2 层
            if (record.value("floor", 0u) != floor_number)
            {
                throw std::runtime_error("idem floor mismatch");
            }
            response->set_error_code(ErrorCode::SUCCESS);
            response->set_new_floor(record.value("new_floor", 0u));
            response->set_exp_gained(record.value("exp", 0u));
            response->set_items_gained_count(record.value("items", 0u));
            LOG_INFO("CompleteFloor 幂等命中: steam_id={} settlement_id={}", steam_id, settlement_id);
            return grpc::Status::OK;
        }
        catch (const std::exception&)
        {
            // 坏数据按未命中继续处理
        }
    }

    // 幂等命中优先：已结算过的同一 settlement_id 直接回放，消耗状态不影响重放。
    // 校验凭据存在/归属/未消费放在布局与进度检查之前，避免被 4008/4007 掩盖。
    if (!CheckSettlementUsable(steam_id, floor_number, settlement_id))
    {
        LOG_WARN("CompleteFloor 结算凭据不可用: steam_id={} floor={} settlement_id={}", steam_id,
                 floor_number, settlement_id);
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    if (!progress)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }
    if (floor_number > progress->highest_floor + 1)
    {
        response->set_error_code(ErrorCode::FLOOR_NOT_UNLOCKED);
        return grpc::Status::OK;
    }

    // 校验客户端上报过布局（30 分钟窗口），并确认参数摘要仍然有效
    std::string layout_digest;
    if (!ReadReportedLayout(steam_id, floor_number, layout_digest))
    {
        response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
        return grpc::Status::OK;
    }
    if (RedisPool::Instance().IsInitialized())
    {
        auto params = RedisPool::Instance().Get(ParamsKey(steam_id, floor_number));
        if (!params.has_value())
        {
            response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
            return grpc::Status::OK;
        }
    }

    // 只接受 SubmitCombatResult 产出且未消费的结算单；无效/过期/已消费一律 4010
    const SettlementGrant grant =
        ConsumeSettlement(steam_id, floor_number, settlement_id);
    if (!grant.ok)
    {
        response->set_error_code(grant.rpc_failed ? ErrorCode::RPC_ERROR : ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    // 推进进度：下一层作为断点，highest_floor 只增不减
    progress->current_floor = floor_number + 1;
    if (floor_number > progress->highest_floor)
    {
        progress->highest_floor = floor_number;
    }
    progress->total_defeats += 1;
    progress->in_progress = true;
    progress->last_save_time = GetCurrentTimestamp();
    if (!TowerProgressManager::Instance().SaveProgress(*progress))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 断点续爬以层+房间为粒度：结算后指向下一层的 0 号房间
    TowerProgressManager::Instance().SaveCheckpoint(steam_id, progress->current_floor, 0);

    // 赛季积分 + 爬塔榜（失败只告警，不影响结算结果）
    ReportSeasonProgress(steam_id, progress->highest_floor, settlement_id, request->is_retry());

    // 一次性凭据用掉即失效；幂等回放走 settlement key，不依赖这两个 key
    if (RedisPool::Instance().IsInitialized())
    {
        RedisPool::Instance().Del(LayoutKey(steam_id, floor_number));
        RedisPool::Instance().Del(ParamsKey(steam_id, floor_number));
    }

    const uint32_t exp_gained = grant.exp;

    nlohmann::json record;
    record["floor"] = floor_number;
    record["new_floor"] = progress->current_floor;
    record["exp"] = exp_gained;
    record["items"] = grant.item_count;
    IdempotencyStore::Save(idem_key, record.dump(), SettlementTtlSeconds());

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_new_floor(progress->current_floor);
    response->set_exp_gained(exp_gained);
    response->set_items_gained_count(grant.item_count);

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

    if (current_floor == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    if (!progress)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 断点只能存在已解锁范围内，避免客户端跳层
    if (current_floor > progress->highest_floor + 1)
    {
        response->set_error_code(ErrorCode::FLOOR_NOT_UNLOCKED);
        return grpc::Status::OK;
    }

    progress->current_floor = current_floor;
    progress->last_save_time = GetCurrentTimestamp();
    progress->in_progress = true;

    if (!TowerProgressManager::Instance().SaveProgress(*progress))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 层+房间检查点：进入某层时从 0 号房间继续
    TowerProgressManager::Instance().SaveCheckpoint(steam_id, current_floor, 0);

    response->set_error_code(ErrorCode::SUCCESS);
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

    if (floor_number == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    auto floor_type = TowerGenerator::Instance().GetFloorType(floor_number);
    response->set_error_code(ErrorCode::SUCCESS);
    response->set_floor_type(static_cast<uint32_t>(floor_type));
    response->set_exp_reward(ConfigManager::Instance().GetUint32("tower", "exp_per_floor", 100) * floor_number);
    response->set_gold_reward(ConfigManager::Instance().GetUint32("tower", "gold_per_floor", 50) * floor_number);
    response->set_item_drop_chance(floor_type == FloorType::Boss ? 100 : (floor_type == FloorType::Elite ? 50 : 20));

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

    // 层+房间检查点一并清掉，避免赛季重置换行后从旧房间继续
    TowerProgressManager::Instance().ClearCheckpoint(steam_id);

    SeasonReset::Finish(steam_id, season_id, step, already_reset ? "noop=1" : "reset=1");

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_reset_state(already_reset ? 1 : 0);
    return grpc::Status::OK;
}
