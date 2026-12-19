#include "SeasonServiceImpl.h"

#include "LeaderboardManager.h"
#include "SeasonManager.h"
#include "SeasonReset.h"
#include "SeasonResetOrchestrator.h"

#include "CommonDef.h"
#include "ConfigManager.h"
#include "DatabasePool.h"
#include "ErrorCode.h"
#include "Logger.h"
#include "RedisPool.h"
#include "SteamIdentity.h"
#include "TimeUtil.h"

#include "item.grpc.pb.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t kSeasonStateSettling = 3;
    constexpr uint32_t kSeasonStateReset = 4;

    uint64_t ReadU64(MYSQL_ROW row, int index)
    {
        if (!row || !row[index]) return 0;
        return std::strtoull(row[index], nullptr, 10);
    }

    uint32_t ReadU32(MYSQL_ROW row, int index)
    {
        if (!row || !row[index]) return 0;
        return static_cast<uint32_t>(std::strtoul(row[index], nullptr, 10));
    }

    uint32_t ResolveSeasonId(uint32_t requested)
    {
        return requested != 0 ? requested : SeasonManager::Instance().GetCurrentSeasonId();
    }

    // 结算中/已重置的赛季拒绝积分写入
    int32_t SeasonWriteError(uint32_t season_id)
    {
        const uint32_t state = SeasonManager::Instance().GetSeasonState(season_id);
        return (state == kSeasonStateSettling || state == kSeasonStateReset) ? ErrorCode::SEASON_SETTLING
                                                                            : ErrorCode::SUCCESS;
    }

    std::string PointsIdempotencyKey(uint64_t steam_id, uint32_t season_id)
    {
        return "season:points:idem:" + std::to_string(steam_id) + ":" + std::to_string(season_id);
    }

    void FillPointsResponse(::SeasonService::AddSeasonPointsResponse* response, uint32_t points,
                            uint32_t daily, uint32_t weekly, uint32_t rank)
    {
        response->set_current_points(points);
        response->set_daily_points(daily);
        response->set_weekly_points(weekly);
        response->set_rank_no(rank);
    }

    // 读取玩家当前赛季积分行（不加锁）
    bool LoadPoints(uint64_t steam_id, uint32_t season_id, uint32_t& points, uint32_t& daily,
                    uint32_t& weekly, uint32_t& rank)
    {
        points = daily = weekly = rank = 0;
        DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
        if (!conn) return false;

        const std::string sql = "SELECT points, daily_points, weekly_points, rank_no FROM season_points"
                                " WHERE steam_id=" + std::to_string(steam_id) +
                                " AND season_id=" + std::to_string(season_id);
        if (!conn->Query(sql)) return false;

        bool found = false;
        if (conn->NextRow())
        {
            MYSQL_ROW row = conn->GetRow();
            points = ReadU32(row, 0);
            daily = ReadU32(row, 1);
            weekly = ReadU32(row, 2);
            rank = ReadU32(row, 3);
            found = true;
        }
        conn->FreeResult();
        return found;
    }

    struct RewardGrant
    {
        bool found = false;
        uint32_t reward_type = 0;
        std::vector<std::pair<uint32_t, uint32_t>> items;      // item_id, count
        std::vector<std::pair<std::string, uint64_t>> currencies; // currency_type, amount
    };

    // 奖励内容来自配置 season.reward_tiers（没有奖励配置表，也不改共享 schema）
    RewardGrant LoadRewardGrant(uint32_t reward_id)
    {
        RewardGrant grant;
        const Json tiers = ConfigManager::Instance().GetJson("season", "reward_tiers");
        if (!tiers.is_array()) return grant;

        for (const auto& tier : tiers)
        {
            if (!tier.is_object() || tier.value("reward_id", 0u) != reward_id) continue;

            grant.found = true;
            grant.reward_type = tier.value("reward_type", 0u);
            if (tier.contains("items") && tier["items"].is_array())
            {
                for (const auto& item : tier["items"])
                {
                    const uint32_t item_id = item.value("item_id", 0u);
                    const uint32_t count = item.value("count", 1u);
                    if (item_id != 0 && count != 0) grant.items.emplace_back(item_id, count);
                }
            }
            if (tier.contains("currencies") && tier["currencies"].is_array())
            {
                for (const auto& currency : tier["currencies"])
                {
                    const std::string type = currency.value("currency_type", std::string());
                    const uint64_t amount = currency.value("amount", static_cast<uint64_t>(0));
                    if (!type.empty() && amount != 0) grant.currencies.emplace_back(type, amount);
                }
            }
            break;
        }
        return grant;
    }
} // namespace

SeasonServiceImpl::SeasonServiceImpl()
{
}

SeasonServiceImpl::~SeasonServiceImpl()
{
}

grpc::Status SeasonServiceImpl::GetCurrentSeason(
    grpc::ServerContext* context,
    const ::SeasonService::GetCurrentSeasonRequest* request,
    ::SeasonService::GetCurrentSeasonResponse* response)
{
    (void)context;
    (void)request;

    auto season = SeasonManager::Instance().GetCurrentSeason();
    if (!season)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_season_id(season->season_id);
    response->set_season_name(season->season_name);
    response->set_start_time(season->start_time);
    response->set_end_time(season->end_time);
    response->set_is_active(season->is_active);
    response->set_season_state(season->season_state);
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetSeasonTasks(
    grpc::ServerContext* context,
    const ::SeasonService::GetSeasonTasksRequest* request,
    ::SeasonService::GetSeasonTasksResponse* response)
{
    const uint64_t steam_id = request->steam_id();

    LOG_INFO("GetSeasonTasks request: steam_id={}, season_id={}", steam_id, request->season_id());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    const uint32_t season_id = ResolveSeasonId(request->season_id());
    auto tasks = SeasonManager::Instance().GetSeasonTasks(steam_id, season_id);

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& task : tasks)
    {
        auto* t = response->add_tasks();
        t->set_task_id(task->task_id);
        t->set_task_name(task->task_name);
        t->set_task_type(task->task_type);
        t->set_target_value(task->target_value);
        t->set_progress(task->progress);
        t->set_completed(task->completed);
    }

    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::CompleteTask(
    grpc::ServerContext* context,
    const ::SeasonService::CompleteTaskRequest* request,
    ::SeasonService::CompleteTaskResponse* response)
{
    const uint64_t steam_id = request->steam_id();

    LOG_INFO("CompleteTask request: steam_id={}, task_id={}", steam_id, request->task_id());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    response->set_error_code(SeasonManager::Instance().CompleteTask(steam_id, request->task_id())
                                 ? ErrorCode::SUCCESS
                                 : ErrorCode::DATABASE_ERROR);
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetLeaderboard(
    grpc::ServerContext* context,
    const ::SeasonService::GetLeaderboardRequest* request,
    ::SeasonService::GetLeaderboardResponse* response)
{
    (void)context;
    (void)request;

    auto entries = LeaderboardManager::Instance().GetTopPlayers(100);

    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& entry : entries)
    {
        auto* e = response->add_entries();
        e->set_steam_id(entry.steam_id);
        e->set_player_name(entry.player_name);
        e->set_rank(entry.rank);
        e->set_floor_reached(entry.floor_reached);
        e->set_score(entry.score);
    }

    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::AddSeasonPoints(
    grpc::ServerContext* context,
    const ::SeasonService::AddSeasonPointsRequest* request,
    ::SeasonService::AddSeasonPointsResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = ResolveSeasonId(request->season_id());
    const int32_t change = request->change_amount();

    LOG_INFO("AddSeasonPoints request: steam_id={}, season_id={}, change={}, source={}/{}", steam_id,
             season_id, change, request->source_type(), request->source_ref());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (season_id == 0 || change == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const int32_t state_error = SeasonWriteError(season_id);
    if (state_error != ErrorCode::SUCCESS)
    {
        response->set_error_code(state_error);
        return grpc::Status::OK;
    }

    // 业务单号幂等：同一个 source_type+source_ref 只记账一次
    const std::string idem_key = PointsIdempotencyKey(steam_id, season_id);
    const std::string idem_field = request->source_type() + ":" + request->source_ref();
    const bool has_redis = RedisPool::Instance().IsInitialized();
    if (has_redis && !request->source_ref().empty())
    {
        try
        {
            if (RedisPool::Instance().HExists(idem_key, idem_field))
            {
                uint32_t points = 0, daily = 0, weekly = 0, rank = 0;
                LoadPoints(steam_id, season_id, points, daily, weekly, rank);
                response->set_error_code(ErrorCode::SUCCESS);
                FillPointsResponse(response, points, daily, weekly, rank);
                return grpc::Status::OK;
            }
        }
        catch (const std::exception& e)
        {
            LOG_WARN("积分幂等查询失败: {}", e.what());
        }
    }

    // 每日/每周上限：以 UTC 天/周为窗口计数（表结构没有日期列，计数放 Redis）
    const uint64_t now = TimeUtil::NowSeconds();
    const std::string day_bucket = std::to_string(now / 86400);
    const std::string week_bucket = std::to_string(now / (7 * 86400));
    const uint32_t daily_limit = ConfigManager::Instance().GetUint32("season", "daily_points_limit", 0);
    const uint32_t weekly_limit = ConfigManager::Instance().GetUint32("season", "weekly_points_limit", 0);
    const std::string daily_key = "season:points:daily:" + std::to_string(steam_id) + ":" + day_bucket;
    const std::string weekly_key = "season:points:weekly:" + std::to_string(steam_id) + ":" + week_bucket;

    if (has_redis && change > 0 && (daily_limit > 0 || weekly_limit > 0))
    {
        try
        {
            const long long daily = daily_limit > 0
                                        ? RedisPool::Instance().IncrBy(daily_key, change)
                                        : 0;
            if (daily_limit > 0 && daily > static_cast<long long>(daily_limit))
            {
                RedisPool::Instance().IncrBy(daily_key, -change);
                response->set_error_code(ErrorCode::SEASON_POINTS_LIMIT);
                return grpc::Status::OK;
            }

            const long long weekly = weekly_limit > 0
                                         ? RedisPool::Instance().IncrBy(weekly_key, change)
                                         : 0;
            if (weekly_limit > 0 && weekly > static_cast<long long>(weekly_limit))
            {
                RedisPool::Instance().IncrBy(weekly_key, -change);
                if (daily_limit > 0) RedisPool::Instance().IncrBy(daily_key, -change);
                response->set_error_code(ErrorCode::SEASON_POINTS_LIMIT);
                return grpc::Status::OK;
            }

            RedisPool::Instance().Expire(daily_key, std::chrono::seconds(2 * 86400));
            RedisPool::Instance().Expire(weekly_key, std::chrono::seconds(15 * 86400));
        }
        catch (const std::exception& e)
        {
            LOG_WARN("积分上限计数失败，跳过上限校验: {}", e.what());
        }
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (!conn->Execute("START TRANSACTION"))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string insert = "INSERT IGNORE INTO season_points (steam_id, season_id, update_time) VALUES (" +
                               std::to_string(steam_id) + "," + std::to_string(season_id) + "," +
                               std::to_string(now) + ")";
    if (!conn->Execute(insert))
    {
        conn->Execute("ROLLBACK");
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string select = "SELECT points, daily_points, weekly_points, rank_no FROM season_points"
                               " WHERE steam_id=" + std::to_string(steam_id) +
                               " AND season_id=" + std::to_string(season_id) + " FOR UPDATE";
    if (!conn->Query(select) || !conn->NextRow())
    {
        conn->FreeResult();
        conn->Execute("ROLLBACK");
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    MYSQL_ROW row = conn->GetRow();
    const uint64_t current_points = ReadU64(row, 0);
    const uint64_t current_daily = ReadU64(row, 1);
    const uint64_t current_weekly = ReadU64(row, 2);
    const uint64_t rank_no = ReadU64(row, 3);
    conn->FreeResult();

    const int64_t points = static_cast<int64_t>(current_points) + change;
    const int64_t daily = static_cast<int64_t>(current_daily) + (change > 0 ? change : 0);
    const int64_t weekly = static_cast<int64_t>(current_weekly) + (change > 0 ? change : 0);
    if (points < 0)
    {
        conn->Execute("ROLLBACK");
        response->set_error_code(ErrorCode::SEASON_POINTS_LIMIT);
        return grpc::Status::OK;
    }

    std::ostringstream update;
    update << "UPDATE season_points SET points=" << points << ", daily_points=" << daily
           << ", weekly_points=" << weekly << ", update_time=" << now
           << " WHERE steam_id=" << steam_id << " AND season_id=" << season_id;
    if (!conn->Execute(update.str()) || !conn->Execute("COMMIT"))
    {
        conn->Execute("ROLLBACK");
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    if (has_redis && !request->source_ref().empty())
    {
        try
        {
            RedisPool::Instance().HSet(idem_key, idem_field, std::to_string(change));
            RedisPool::Instance().Expire(idem_key, std::chrono::seconds(7 * 86400));
        }
        catch (const std::exception& e)
        {
            LOG_WARN("积分幂等标记写入失败: {}", e.what());
        }
    }

    response->set_error_code(ErrorCode::SUCCESS);
    FillPointsResponse(response, static_cast<uint32_t>(points), static_cast<uint32_t>(daily),
                       static_cast<uint32_t>(weekly), static_cast<uint32_t>(rank_no));
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetSeasonSnapshot(
    grpc::ServerContext* context,
    const ::SeasonService::GetSeasonSnapshotRequest* request,
    ::SeasonService::GetSeasonSnapshotResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = ResolveSeasonId(request->season_id());

    LOG_INFO("GetSeasonSnapshot request: steam_id={}, season_id={}", steam_id, season_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    response->set_season_id(season_id);
    if (season_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string sql =
        "SELECT points, rank_no, peak_level, highest_floor, reset_state FROM season_points WHERE steam_id=" +
        std::to_string(steam_id) + " AND season_id=" + std::to_string(season_id);
    if (!conn->Query(sql))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    if (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        response->set_points(ReadU32(row, 0));
        response->set_rank_no(ReadU32(row, 1));
        response->set_peak_level(ReadU32(row, 2));
        response->set_highest_floor(ReadU32(row, 3));
        response->set_reset_state(ReadU32(row, 4));
    }
    conn->FreeResult();
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::ClaimReward(
    grpc::ServerContext* context,
    const ::SeasonService::ClaimRewardRequest* request,
    ::SeasonService::ClaimRewardResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = ResolveSeasonId(request->season_id());
    const uint32_t reward_id = request->reward_id();

    LOG_INFO("ClaimReward request: steam_id={}, season_id={}, reward_id={}", steam_id, season_id, reward_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (season_id == 0 || reward_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string select =
        "SELECT reward_type, claim_state, delivery_ref FROM season_reward_claims WHERE steam_id=" +
        std::to_string(steam_id) + " AND season_id=" + std::to_string(season_id) +
        " AND reward_id=" + std::to_string(reward_id);
    if (!conn->Query(select) || !conn->NextRow())
    {
        conn->FreeResult();
        // 领奖单必须由编排第 3 步生成，查不到按“奖励不存在”处理
        response->set_error_code(ErrorCode::SEASON_CLAIM_INVALID);
        return grpc::Status::OK;
    }

    uint32_t reward_type = 0;
    uint32_t claim_state = 0;
    std::string delivery_ref;
    {
        MYSQL_ROW row = conn->GetRow();
        reward_type = ReadU32(row, 0);
        claim_state = ReadU32(row, 1);
        delivery_ref = (row && row[2]) ? row[2] : "";
    }
    conn->FreeResult();

    if (claim_state == 2)
    {
        // 已领取：幂等回放
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_claim_state(claim_state);
        response->set_delivery_ref(delivery_ref);
        return grpc::Status::OK;
    }
    if (claim_state == 1)
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_claim_state(claim_state);
        return grpc::Status::OK;
    }

    const RewardGrant grant = LoadRewardGrant(reward_id);
    if (!grant.found)
    {
        response->set_error_code(ErrorCode::SEASON_CLAIM_INVALID);
        return grpc::Status::OK;
    }

    // 抢占领取中状态，避免并发重复发奖
    conn->Execute("UPDATE season_reward_claims SET claim_state=1, update_time=" +
                  std::to_string(TimeUtil::NowSeconds()) + " WHERE steam_id=" + std::to_string(steam_id) +
                  " AND season_id=" + std::to_string(season_id) + " AND reward_id=" +
                  std::to_string(reward_id) + " AND claim_state IN (0,3,5)");

    const std::string claim_id = request->claim_id().empty()
                                     ? "season:" + std::to_string(season_id) + ":" + std::to_string(reward_id) +
                                           ":" + std::to_string(steam_id)
                                     : request->claim_id();

    auto channel = SeasonResetOrchestrator::Instance().ChannelFor("ItemService");
    if (!channel)
    {
        conn->Execute("UPDATE season_reward_claims SET claim_state=0 WHERE steam_id=" +
                      std::to_string(steam_id) + " AND season_id=" + std::to_string(season_id) +
                      " AND reward_id=" + std::to_string(reward_id));
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    grpc::ClientContext item_context;
    SteamIdentity::ApplyInternalMetadata(item_context, steam_id);
    item_context.set_deadline(std::chrono::system_clock::now() +
                              std::chrono::milliseconds(ConfigManager::Instance().GetUint32(
                                  "season", "step_timeout_ms", 30000)));

    ::ItemService::GrantItemsRequest grant_request;
    ::ItemService::GrantItemsResponse grant_response;
    grant_request.set_steam_id(steam_id);
    grant_request.set_idempotency_key(claim_id);
    grant_request.set_source_type("赛季");
    grant_request.set_source_ref("season:" + std::to_string(season_id) + ":reward:" + std::to_string(reward_id));
    for (const auto& [item_id, count] : grant.items)
    {
        auto* item = grant_request.add_items();
        item->set_item_id(item_id);
        item->set_count(count);
    }
    for (const auto& [type, amount] : grant.currencies)
    {
        auto* currency = grant_request.add_currencies();
        currency->set_currency_type(type);
        currency->set_amount(amount);
    }

    grpc::Status status =
        ::ItemService::ItemService::NewStub(channel)->GrantItems(&item_context, grant_request, &grant_response);

    if (!status.ok() || grant_response.error_code() != ErrorCode::SUCCESS)
    {
        LOG_ERROR("领奖发道具失败: steam_id={} season={} reward={} grpc={} code={}", steam_id, season_id,
                  reward_id, static_cast<int>(status.error_code()), grant_response.error_code());
        conn->Execute("UPDATE season_reward_claims SET claim_state=5, update_time=" +
                      std::to_string(TimeUtil::NowSeconds()) + " WHERE steam_id=" + std::to_string(steam_id) +
                      " AND season_id=" + std::to_string(season_id) + " AND reward_id=" +
                      std::to_string(reward_id));
        response->set_error_code(status.ok() ? grant_response.error_code() : ErrorCode::RPC_ERROR);
        response->set_claim_state(5);
        return grpc::Status::OK;
    }

    const std::string delivery = grant_response.operation_id();
    const uint32_t now = static_cast<uint32_t>(TimeUtil::NowSeconds());
    std::ostringstream update;
    update << "UPDATE season_reward_claims SET claim_state=2, claim_time=" << now << ", delivery_ref='"
           << conn->EscapeString(delivery) << "', update_time=" << now << " WHERE steam_id=" << steam_id
           << " AND season_id=" << season_id << " AND reward_id=" << reward_id;
    conn->Execute(update.str());

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_claim_state(2);
    response->set_delivery_ref(delivery);
    (void)reward_type;
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetClaimState(
    grpc::ServerContext* context,
    const ::SeasonService::GetClaimStateRequest* request,
    ::SeasonService::GetClaimStateResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = ResolveSeasonId(request->season_id());

    LOG_INFO("GetClaimState request: steam_id={}, season_id={}", steam_id, season_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    const std::string sql =
        "SELECT reward_id, reward_type, claim_state, claim_time, delivery_ref FROM season_reward_claims"
        " WHERE steam_id=" + std::to_string(steam_id) + " AND season_id=" + std::to_string(season_id) +
        " ORDER BY reward_id";
    if (!conn->Query(sql))
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    while (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        auto* claim = response->add_claims();
        claim->set_reward_id(ReadU32(row, 0));
        claim->set_reward_type(ReadU32(row, 1));
        claim->set_claim_state(ReadU32(row, 2));
        claim->set_claim_time(ReadU64(row, 3));
        claim->set_delivery_ref((row && row[4]) ? row[4] : "");
    }
    conn->FreeResult();
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::FreezeSeason(
    grpc::ServerContext* context,
    const ::SeasonService::FreezeSeasonRequest* request,
    ::SeasonService::FreezeSeasonResponse* response)
{
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint32_t season_id = ResolveSeasonId(request->season_id());
    LOG_INFO("FreezeSeason request: season_id={}, step={}", season_id, request->step());

    if (season_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    if (request->step() == 0)
    {
        // step=0：执行完整 9 步编排（运营/定时器入口），失败可从同一 season_id 续跑
        const bool already = SeasonReset::IsDone(0, season_id, 1);
        std::string error;
        const bool ok = SeasonResetOrchestrator::Instance().Run(season_id, error);
        response->set_error_code(ok ? ErrorCode::SUCCESS : ErrorCode::FAILED);
        response->set_reset_state(already ? 1 : 0);
        if (!ok) LOG_ERROR("赛季编排失败: {}", error);
        return grpc::Status::OK;
    }

    const bool already = SeasonReset::IsDone(0, season_id, 1);
    std::string error;
    const bool ok = SeasonResetOrchestrator::Instance().RunStep(season_id, 1, error);
    response->set_error_code(ok ? ErrorCode::SUCCESS : ErrorCode::FAILED);
    response->set_reset_state(already ? 1 : 0);
    if (!ok) LOG_ERROR("冻结赛季失败: {}", error);
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::SnapshotRanking(
    grpc::ServerContext* context,
    const ::SeasonService::SnapshotRankingRequest* request,
    ::SeasonService::SnapshotRankingResponse* response)
{
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint32_t season_id = ResolveSeasonId(request->season_id());
    LOG_INFO("SnapshotRanking request: season_id={}, step={}", season_id, request->step());

    if (season_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const bool already = SeasonReset::IsDone(0, season_id, 2);
    std::string error;
    const bool ok = SeasonResetOrchestrator::Instance().RunStep(season_id, 2, error);
    response->set_error_code(ok ? ErrorCode::SUCCESS : ErrorCode::FAILED);
    response->set_reset_state(already ? 1 : 0);
    if (!ok)
    {
        LOG_ERROR("排名快照失败: {}", error);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (conn)
    {
        const std::string sql = "SELECT COUNT(*) FROM season_points WHERE season_id=" +
                                std::to_string(season_id) + " AND rank_no>0";
        if (conn->Query(sql) && conn->NextRow())
        {
            response->set_participant_count(ReadU32(conn->GetRow(), 0));
        }
        conn->FreeResult();
    }
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GenerateRewardClaims(
    grpc::ServerContext* context,
    const ::SeasonService::GenerateRewardClaimsRequest* request,
    ::SeasonService::GenerateRewardClaimsResponse* response)
{
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint32_t season_id = ResolveSeasonId(request->season_id());
    LOG_INFO("GenerateRewardClaims request: season_id={}, step={}", season_id, request->step());

    if (season_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const bool already = SeasonReset::IsDone(0, season_id, 3);
    std::string error;
    const bool ok = SeasonResetOrchestrator::Instance().RunStep(season_id, 3, error);
    response->set_error_code(ok ? ErrorCode::SUCCESS : ErrorCode::FAILED);
    response->set_reset_state(already ? 1 : 0);
    if (!ok)
    {
        LOG_ERROR("生成领奖单失败: {}", error);
        return grpc::Status::OK;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (conn)
    {
        const std::string sql = "SELECT COUNT(*) FROM season_reward_claims WHERE season_id=" +
                                std::to_string(season_id);
        if (conn->Query(sql) && conn->NextRow())
        {
            response->set_claim_count(ReadU32(conn->GetRow(), 0));
        }
        conn->FreeResult();
    }
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::OpenNextSeason(
    grpc::ServerContext* context,
    const ::SeasonService::OpenNextSeasonRequest* request,
    ::SeasonService::OpenNextSeasonResponse* response)
{
    grpc::Status internal = SteamIdentity::RequireInternal(context);
    if (!internal.ok()) return internal;

    const uint32_t season_id = ResolveSeasonId(request->season_id());
    LOG_INFO("OpenNextSeason request: season_id={}, step={}", season_id, request->step());

    if (season_id == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const bool already = SeasonReset::IsDone(0, season_id, 9);
    std::string error;
    const bool ok = SeasonResetOrchestrator::Instance().RunStep(season_id, 9, error);
    response->set_error_code(ok ? ErrorCode::SUCCESS : ErrorCode::FAILED);
    response->set_reset_state(already ? 1 : 0);
    if (!ok)
    {
        LOG_ERROR("开启新赛季失败: {}", error);
        return grpc::Status::OK;
    }

    response->set_new_season_id(SeasonManager::Instance().GetCurrentSeasonId());
    return grpc::Status::OK;
}
