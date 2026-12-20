#include "SeasonServiceImpl.h"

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

    struct PointsOutcome
    {
        int32_t error_code = ErrorCode::SUCCESS;
        uint32_t points = 0;
        uint32_t daily = 0;
        uint32_t weekly = 0;
        uint32_t rank = 0;
        uint32_t applied = 0;
        bool truncated = false;
    };

    uint32_t TierIndex(uint32_t points)
    {
        const Json thresholds = ConfigManager::Instance().GetJson("season", "tier_thresholds");
        if (!thresholds.is_array() || thresholds.empty()) return 0;

        uint32_t tier = 0;
        uint32_t index = 0;
        for (const auto& threshold : thresholds)
        {
            if (!threshold.is_number_unsigned() && !threshold.is_number_integer()) continue;
            if (points >= threshold.get<uint32_t>()) tier = index;
            ++index;
        }
        return tier;
    }

    std::string SeasonLeaderboardKey(uint32_t season_id)
    {
        return "leaderboard:season:" + std::to_string(season_id);
    }

    std::string TowerLeaderboardKey(uint32_t season_id)
    {
        return "leaderboard:tower:" + std::to_string(season_id);
    }

    // 积分记账：AddSeasonPoints 与任务完成共用。
    //
    // 上限口径：每日/每周计数在 Redis（表里没有日期列），超出上限时**截断**本次增量，
    // 只记入剩余额度；额度已用完返回 4111。业务单号幂等：同一个 source_ref 只记一次。
    PointsOutcome ApplyPoints(uint64_t steam_id, uint32_t season_id, int32_t change,
                              const std::string& source_type, const std::string& source_ref)
    {
        PointsOutcome outcome;

        const int32_t state_error = SeasonWriteError(season_id);
        if (state_error != ErrorCode::SUCCESS)
        {
            outcome.error_code = state_error;
            return outcome;
        }

        const bool has_redis = RedisPool::Instance().IsInitialized();
        const std::string idem_key = PointsIdempotencyKey(steam_id, season_id);
        const std::string idem_field = source_type + ":" + source_ref;
        const bool use_idem = has_redis && !source_ref.empty();

        if (use_idem)
        {
            try
            {
                if (RedisPool::Instance().HExists(idem_key, idem_field))
                {
                    LoadPoints(steam_id, season_id, outcome.points, outcome.daily, outcome.weekly,
                               outcome.rank);
                    return outcome;
                }
            }
            catch (const std::exception& e)
            {
                LOG_WARN("积分幂等查询失败: {}", e.what());
            }
        }

        const uint64_t now = TimeUtil::NowSeconds();
        const std::string daily_key = "season:points:daily:" + std::to_string(steam_id) + ":" +
                                      std::to_string(now / 86400);
        const std::string weekly_key = "season:points:weekly:" + std::to_string(steam_id) + ":" +
                                       std::to_string(now / (7 * 86400));
        const int64_t daily_limit = ConfigManager::Instance().GetUint32("season", "daily_points_limit", 0);
        const int64_t weekly_limit = ConfigManager::Instance().GetUint32("season", "weekly_points_limit", 0);

        int64_t applied = change;
        bool reserved = false;
        if (change > 0 && has_redis && (daily_limit > 0 || weekly_limit > 0))
        {
            try
            {
                int64_t daily_used = 0;
                int64_t weekly_used = 0;
                if (auto value = RedisPool::Instance().Get(daily_key); value.has_value())
                {
                    daily_used = std::strtoll(value->c_str(), nullptr, 10);
                }
                if (auto value = RedisPool::Instance().Get(weekly_key); value.has_value())
                {
                    weekly_used = std::strtoll(value->c_str(), nullptr, 10);
                }

                if (daily_limit > 0)
                {
                    applied = std::min(applied, std::max<int64_t>(0, daily_limit - daily_used));
                }
                if (weekly_limit > 0)
                {
                    applied = std::min(applied, std::max<int64_t>(0, weekly_limit - weekly_used));
                }

                if (applied <= 0)
                {
                    outcome.error_code = ErrorCode::SEASON_POINTS_LIMIT;
                    return outcome;
                }
                outcome.truncated = applied < change;

                RedisPool::Instance().IncrBy(daily_key, applied);
                RedisPool::Instance().Expire(daily_key, std::chrono::seconds(2 * 86400));
                RedisPool::Instance().IncrBy(weekly_key, applied);
                RedisPool::Instance().Expire(weekly_key, std::chrono::seconds(15 * 86400));
                reserved = true;
            }
            catch (const std::exception& e)
            {
                LOG_WARN("积分上限计数失败，跳过上限校验: {}", e.what());
                applied = change;
            }
        }

        auto rollback_quota = [&] {
            if (!reserved || !has_redis) return;
            try
            {
                RedisPool::Instance().IncrBy(daily_key, -applied);
                RedisPool::Instance().IncrBy(weekly_key, -applied);
            }
            catch (const std::exception& e)
            {
                LOG_WARN("积分额度回滚失败: {}", e.what());
            }
        };

        DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
        if (!conn)
        {
            rollback_quota();
            outcome.error_code = ErrorCode::DATABASE_ERROR;
            return outcome;
        }

        if (!conn->Execute("START TRANSACTION"))
        {
            rollback_quota();
            outcome.error_code = ErrorCode::DATABASE_ERROR;
            return outcome;
        }

        const std::string insert =
            "INSERT IGNORE INTO season_points (steam_id, season_id, update_time) VALUES (" +
            std::to_string(steam_id) + "," + std::to_string(season_id) + "," + std::to_string(now) + ")";
        if (!conn->Execute(insert))
        {
            conn->Execute("ROLLBACK");
            rollback_quota();
            outcome.error_code = ErrorCode::DATABASE_ERROR;
            return outcome;
        }

        const std::string select = "SELECT points, daily_points, weekly_points, rank_no FROM season_points"
                                   " WHERE steam_id=" + std::to_string(steam_id) +
                                   " AND season_id=" + std::to_string(season_id) + " FOR UPDATE";
        if (!conn->Query(select) || !conn->NextRow())
        {
            conn->FreeResult();
            conn->Execute("ROLLBACK");
            rollback_quota();
            outcome.error_code = ErrorCode::DATABASE_ERROR;
            return outcome;
        }

        MYSQL_ROW row = conn->GetRow();
        const int64_t current_points = static_cast<int64_t>(ReadU64(row, 0));
        const int64_t current_daily = static_cast<int64_t>(ReadU64(row, 1));
        const int64_t current_weekly = static_cast<int64_t>(ReadU64(row, 2));
        const int64_t rank_no = static_cast<int64_t>(ReadU64(row, 3));
        conn->FreeResult();

        const int64_t points = std::max<int64_t>(0, current_points + applied);
        const int64_t daily = current_daily + std::max<int64_t>(0, applied);
        const int64_t weekly = current_weekly + std::max<int64_t>(0, applied);

        std::ostringstream update;
        update << "UPDATE season_points SET points=" << points << ", daily_points=" << daily
               << ", weekly_points=" << weekly << ", update_time=" << now
               << " WHERE steam_id=" << steam_id << " AND season_id=" << season_id;
        if (!conn->Execute(update.str()) || !conn->Execute("COMMIT"))
        {
            conn->Execute("ROLLBACK");
            rollback_quota();
            outcome.error_code = ErrorCode::DATABASE_ERROR;
            return outcome;
        }

        if (has_redis)
        {
            try
            {
                RedisPool::Instance().ZAdd(SeasonLeaderboardKey(season_id), static_cast<double>(points),
                                           std::to_string(steam_id));
                if (use_idem)
                {
                    RedisPool::Instance().HSet(idem_key, idem_field, std::to_string(applied));
                    RedisPool::Instance().Expire(idem_key, std::chrono::seconds(7 * 86400));
                }
            }
            catch (const std::exception& e)
            {
                LOG_WARN("积分榜单/幂等写入失败: {}", e.what());
            }
        }

        outcome.points = static_cast<uint32_t>(points);
        outcome.daily = static_cast<uint32_t>(daily);
        outcome.weekly = static_cast<uint32_t>(weekly);
        outcome.rank = static_cast<uint32_t>(rank_no);
        outcome.applied = static_cast<uint32_t>(std::max<int64_t>(0, applied));
        return outcome;
    }

    struct TaskRecord
    {
        bool found = false;
        uint32_t target = 0;
        uint32_t progress = 0;
        uint32_t reward_id = 0;
        bool completed = false;
    };

    // 任务进度与完成发奖：达到 target 时置 completed、发赛季积分并生成领奖单
    bool AdvanceTask(uint64_t steam_id, uint32_t season_id, uint32_t task_id, uint32_t delta,
                     TaskRecord& out, uint32_t& points_awarded, int32_t& error_code)
    {
        error_code = ErrorCode::SUCCESS;
        points_awarded = 0;

        DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
        if (!conn)
        {
            error_code = ErrorCode::DATABASE_ERROR;
            return false;
        }

        if (!conn->Execute("START TRANSACTION"))
        {
            error_code = ErrorCode::DATABASE_ERROR;
            return false;
        }

        const std::string select =
            "SELECT target_value, progress, completed, reward_id FROM season_tasks WHERE steam_id=" +
            std::to_string(steam_id) + " AND season_id=" + std::to_string(season_id) +
            " AND task_id=" + std::to_string(task_id) + " FOR UPDATE";
        if (!conn->Query(select))
        {
            conn->Execute("ROLLBACK");
            error_code = ErrorCode::DATABASE_ERROR;
            return false;
        }
        if (!conn->NextRow())
        {
            conn->FreeResult();
            conn->Execute("ROLLBACK");
            error_code = ErrorCode::RESOURCE_NOT_FOUND;
            return false;
        }

        MYSQL_ROW row = conn->GetRow();
        out.found = true;
        out.target = ReadU32(row, 0);
        out.progress = ReadU32(row, 1);
        out.completed = ReadU32(row, 2) == 1;
        out.reward_id = ReadU32(row, 3);
        conn->FreeResult();

        const bool was_completed = out.completed;
        const uint32_t new_progress =
            out.target == 0 ? out.progress + delta : std::min(out.target, out.progress + delta);
        out.progress = new_progress;
        out.completed = out.completed || (out.target > 0 && new_progress >= out.target);

        const std::string update =
            "UPDATE season_tasks SET progress=" + std::to_string(out.progress) +
            ", completed=" + (out.completed ? "1" : "0") + " WHERE steam_id=" + std::to_string(steam_id) +
            " AND season_id=" + std::to_string(season_id) + " AND task_id=" + std::to_string(task_id);
        if (!conn->Execute(update) || !conn->Execute("COMMIT"))
        {
            conn->Execute("ROLLBACK");
            error_code = ErrorCode::DATABASE_ERROR;
            return false;
        }

        if (was_completed || !out.completed)
        {
            return true;
        }

        // 首次达成：发赛季积分（受每日/每周上限约束）
        const uint32_t task_points = ConfigManager::Instance().GetUint32("season", "task_points", 0);
        if (task_points > 0)
        {
            const PointsOutcome points =
                ApplyPoints(steam_id, season_id, static_cast<int32_t>(task_points), "task",
                            std::to_string(task_id));
            points_awarded = points.applied;
            if (points.error_code != ErrorCode::SUCCESS
                && points.error_code != ErrorCode::SEASON_POINTS_LIMIT)
            {
                LOG_WARN("任务积分发放失败: steam_id={} task={} code={}", steam_id, task_id,
                         points.error_code);
            }
        }

        // 生成领奖单：走 season_reward_claims，ClaimReward 用 claim_id 幂等发放
        if (out.reward_id > 0)
        {
            const uint32_t now = static_cast<uint32_t>(TimeUtil::NowSeconds());
            std::ostringstream claim_sql;
            claim_sql << "INSERT IGNORE INTO season_reward_claims (steam_id, season_id, reward_id,"
                         " reward_type, claim_state, create_time, update_time) VALUES ("
                      << steam_id << "," << season_id << "," << out.reward_id << ",4,0," << now << ","
                      << now << ")";
            if (!conn->Execute(claim_sql.str()))
            {
                LOG_WARN("任务领奖单生成失败: steam_id={} task={}", steam_id, task_id);
            }
        }

        return true;
    }

    std::vector<::SeasonService::LeaderboardEntry> LoadLeaderboardFromDb(uint32_t season_id, uint32_t type,
                                                                        uint32_t limit)
    {
        std::vector<::SeasonService::LeaderboardEntry> entries;
        DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
        if (!conn) return entries;

        std::string sql;
        if (type == 2)
        {
            sql = "SELECT steam_id, highest_floor FROM player_tower_progress ORDER BY highest_floor DESC,"
                  " steam_id ASC LIMIT " + std::to_string(limit);
        }
        else
        {
            sql = "SELECT steam_id, points FROM season_points WHERE season_id=" +
                  std::to_string(season_id) + " ORDER BY points DESC, steam_id ASC LIMIT " +
                  std::to_string(limit);
        }

        if (conn->Query(sql))
        {
            uint32_t rank = 1;
            while (conn->NextRow())
            {
                MYSQL_ROW row = conn->GetRow();
                if (!row) continue;
                auto* entry = &entries.emplace_back();
                entry->set_steam_id(ReadU64(row, 0));
                entry->set_player_name("Player_" + std::to_string(ReadU64(row, 0)));
                entry->set_rank(rank++);
                entry->set_score(ReadU32(row, 1));
                entry->set_floor_reached(ReadU32(row, 1));
            }
            conn->FreeResult();
        }
        return entries;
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
    const uint64_t steam_id = request->steam_id();
    if (steam_id != 0)
    {
        grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
        if (!identity.ok()) return identity;
    }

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

    const uint64_t now = TimeUtil::NowSeconds();
    if (season->end_time > now)
    {
        response->set_remaining_seconds(static_cast<uint32_t>(season->end_time - now));
    }

    if (steam_id != 0)
    {
        uint32_t points = 0, daily = 0, weekly = 0, rank = 0;
        if (!LoadPoints(steam_id, season->season_id, points, daily, weekly, rank))
        {
            points = daily = weekly = rank = 0;
        }
        response->set_current_points(points);
        response->set_daily_points(daily);
        response->set_weekly_points(weekly);
        response->set_rank_no(rank);
        response->set_tier(TierIndex(points));
    }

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
    const uint32_t season_id = ResolveSeasonId(0);

    LOG_INFO("CompleteTask request: steam_id={}, task_id={}", steam_id, request->task_id());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    TaskRecord task;
    uint32_t points_awarded = 0;
    int32_t error_code = ErrorCode::SUCCESS;
    if (!AdvanceTask(steam_id, season_id, request->task_id(), UINT32_MAX, task, points_awarded,
                     error_code))
    {
        response->set_error_code(error_code);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::UpdateTaskProgress(
    grpc::ServerContext* context,
    const ::SeasonService::UpdateTaskProgressRequest* request,
    ::SeasonService::UpdateTaskProgressResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t season_id = ResolveSeasonId(request->season_id());

    LOG_INFO("UpdateTaskProgress request: steam_id={}, season_id={}, task_id={}, delta={}", steam_id,
             season_id, request->task_id(), request->progress_delta());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (season_id == 0 || request->task_id() == 0 || request->progress_delta() <= 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    TaskRecord task;
    uint32_t points_awarded = 0;
    int32_t error_code = ErrorCode::SUCCESS;
    if (!AdvanceTask(steam_id, season_id, request->task_id(),
                     static_cast<uint32_t>(request->progress_delta()), task, points_awarded, error_code))
    {
        response->set_error_code(error_code);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_task_id(request->task_id());
    response->set_progress(task.progress);
    response->set_completed(task.completed);
    response->set_points_awarded(points_awarded);
    return grpc::Status::OK;
}

grpc::Status SeasonServiceImpl::GetLeaderboard(
    grpc::ServerContext* context,
    const ::SeasonService::GetLeaderboardRequest* request,
    ::SeasonService::GetLeaderboardResponse* response)
{
    (void)context;

    const uint32_t season_id = ResolveSeasonId(0);
    const uint32_t type = request->leaderboard_type() == 2 ? 2 : 1;
    const uint32_t limit = std::min<uint32_t>(request->limit() == 0 ? 100 : request->limit(), 500);
    const std::string key = type == 2 ? TowerLeaderboardKey(season_id) : SeasonLeaderboardKey(season_id);

    response->set_error_code(ErrorCode::SUCCESS);

    // 榜单读取 Redis ZSet（实时分数），Redis 无数据时回落到 MySQL 快照
    bool from_redis = false;
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            const auto records =
                RedisPool::Instance().ZRevRangeWithScores(key, 0, static_cast<long long>(limit) - 1);
            uint32_t rank = 1;
            for (const auto& [member, score] : records)
            {
                auto* entry = response->add_entries();
                entry->set_steam_id(std::strtoull(member.c_str(), nullptr, 10));
                entry->set_player_name("Player_" + member);
                entry->set_rank(rank++);
                entry->set_score(static_cast<uint32_t>(score));
                if (type == 2)
                {
                    entry->set_floor_reached(static_cast<uint32_t>(score));
                }
            }
            from_redis = !records.empty();
        }
        catch (const std::exception& e)
        {
            LOG_WARN("读取榜单 ZSet 失败，回落 MySQL: {}", e.what());
        }
    }

    if (!from_redis)
    {
        for (auto& entry : LoadLeaderboardFromDb(season_id, type, limit))
        {
            *response->add_entries() = std::move(entry);
        }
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

    // 记账逻辑（幂等/上限截断/落库/榜单）与任务发奖共用 ApplyPoints
    const PointsOutcome outcome =
        ApplyPoints(steam_id, season_id, change, request->source_type(), request->source_ref());
    response->set_error_code(outcome.error_code);
    FillPointsResponse(response, outcome.points, outcome.daily, outcome.weekly, outcome.rank);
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
