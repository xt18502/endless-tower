#include "SeasonResetOrchestrator.h"

#include "SeasonManager.h"
#include "SeasonReset.h"

#include "CommonDef.h"
#include "ConfigManager.h"
#include "DatabasePool.h"
#include "ErrorCode.h"
#include "Logger.h"
#include "SteamIdentity.h"
#include "TimeUtil.h"

#include "character_growth.grpc.pb.h"
#include "item.grpc.pb.h"
#include "skill_resonance.grpc.pb.h"
#include "skill_system.grpc.pb.h"
#include "tower_climb.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <chrono>
#include <cstdlib>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace
{
    constexpr uint32_t kStepFreezeSeason = 1;
    constexpr uint32_t kStepSnapshotRanking = 2;
    constexpr uint32_t kStepRewardClaims = 3;
    constexpr uint32_t kStepCharacterGrowth = 4;
    constexpr uint32_t kStepSkillSystem = 5;
    constexpr uint32_t kStepItem = 6;
    constexpr uint32_t kStepResonance = 7;
    constexpr uint32_t kStepTowerClimb = 8;
    constexpr uint32_t kStepOpenNextSeason = 9;
    constexpr uint32_t kLastStep = kStepOpenNextSeason;

    std::mutex g_channel_mutex;
    std::unordered_map<std::string, std::shared_ptr<grpc::Channel>> g_channels;

    uint32_t StepTimeoutMs()
    {
        return ConfigManager::Instance().GetUint32("season", "step_timeout_ms", 30000);
    }

    uint32_t Now()
    {
        return static_cast<uint32_t>(TimeUtil::NowSeconds());
    }

    std::shared_ptr<grpc::ClientContext> MakeContext(uint64_t steam_id)
    {
        auto context = std::make_shared<grpc::ClientContext>();
        SteamIdentity::ApplyInternalMetadata(*context, steam_id);
        context->set_deadline(std::chrono::system_clock::now() +
                              std::chrono::milliseconds(StepTimeoutMs()));
        return context;
    }

    struct RewardTier
    {
        uint32_t max_rank = 0;
        uint32_t reward_id = 0;
        uint32_t reward_type = 0;
    };

    std::vector<RewardTier> LoadRewardTiers()
    {
        std::vector<RewardTier> tiers;
        const Json configured = ConfigManager::Instance().GetJson("season", "reward_tiers");
        if (!configured.is_array()) return tiers;

        for (const auto& entry : configured)
        {
            if (!entry.is_object()) continue;
            RewardTier tier;
            tier.max_rank = entry.value("max_rank", 0u);
            tier.reward_id = entry.value("reward_id", 0u);
            tier.reward_type = entry.value("reward_type", 0u);
            if (tier.max_rank > 0 && tier.reward_id > 0) tiers.push_back(tier);
        }
        return tiers;
    }

    const RewardTier* MatchTier(const std::vector<RewardTier>& tiers, uint32_t rank)
    {
        const RewardTier* best = nullptr;
        for (const auto& tier : tiers)
        {
            if (rank <= tier.max_rank && (best == nullptr || tier.max_rank < best->max_rank))
            {
                best = &tier;
            }
        }
        return best;
    }
} // namespace

SeasonResetOrchestrator& SeasonResetOrchestrator::Instance()
{
    static SeasonResetOrchestrator instance;
    return instance;
}

std::string SeasonResetOrchestrator::ResolveTarget(const std::string& service_name)
{
    auto& config = ConfigManager::Instance();

    const Json season_services = config.GetJson("season", "services");
    if (season_services.is_object())
    {
        const auto it = season_services.find(service_name);
        if (it != season_services.end() && it->is_string())
        {
            return it->get<std::string>();
        }
    }

    const Json gateway_services = config.GetJson("gateway", "services");
    if (gateway_services.is_object())
    {
        const auto it = gateway_services.find(service_name);
        if (it != gateway_services.end() && it->is_string())
        {
            return it->get<std::string>();
        }
    }

    uint16_t port = 0;
    if (service_name == "CharacterGrowthService") port = ServicePort::CHARACTER_GROWTH;
    else if (service_name == "SkillSystemService") port = ServicePort::SKILL_SYSTEM;
    else if (service_name == "TowerClimbService") port = ServicePort::TOWER_CLIMB;
    else if (service_name == "SkillResonanceService") port = ServicePort::SKILL_RESONANCE;
    else if (service_name == "ItemService") port = ServicePort::ITEM;

    if (port == 0) return std::string();
    return "127.0.0.1:" + std::to_string(port);
}

std::shared_ptr<grpc::Channel> SeasonResetOrchestrator::ChannelFor(const std::string& service_name)
{
    const std::string target = ResolveTarget(service_name);
    if (target.empty()) return nullptr;

    std::lock_guard<std::mutex> lock(g_channel_mutex);
    const auto it = g_channels.find(target);
    if (it != g_channels.end()) return it->second;

    grpc::ChannelArguments args;
    args.SetMaxReceiveMessageSize(16 * 1024 * 1024);
    args.SetInt(GRPC_ARG_ENABLE_RETRIES, 0);
    auto channel = grpc::CreateCustomChannel(target, grpc::InsecureChannelCredentials(), args);
    g_channels[target] = channel;
    LOG_INFO("[season-reset] 建立到 {} ({}) 的内部通道", service_name, target);
    return channel;
}

std::vector<uint64_t> SeasonResetOrchestrator::LoadParticipants(uint32_t season_id)
{
    std::vector<uint64_t> participants;

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn) return participants;

    const std::string sql = "SELECT steam_id FROM season_points WHERE season_id=" +
                            std::to_string(season_id) + " ORDER BY points DESC, steam_id ASC";
    if (!conn->Query(sql)) return participants;

    while (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        if (row && row[0]) participants.push_back(std::strtoull(row[0], nullptr, 10));
    }
    conn->FreeResult();
    return participants;
}

bool SeasonResetOrchestrator::Run(uint32_t season_id, std::string& error)
{
    error.clear();
    if (season_id == 0)
    {
        error = "season_id 不能为 0";
        return false;
    }

    auto progress = SeasonReset::LoadProgress(season_id);
    if (progress.state == "completed")
    {
        LOG_INFO("[season-reset] season={} 已完成（幂等直接返回）", season_id);
        return true;
    }

    if (progress.last_completed_step > 0)
    {
        LOG_WARN("[season-reset] season={} 从第 {} 步续跑", season_id, progress.last_completed_step + 1);
    }
    else
    {
        LOG_INFO("[season-reset] season={} 开始编排", season_id);
    }

    progress.state = "running";
    SeasonReset::SaveProgress(season_id, progress);

    for (uint32_t step = progress.last_completed_step + 1; step <= kLastStep; ++step)
    {
        std::string step_error;
        if (!RunStep(season_id, step, step_error))
        {
            progress.state = "failed";
            SeasonReset::SaveProgress(season_id, progress);
            error = "第 " + std::to_string(step) + " 步失败：" + step_error;
            // trace_id 统一为 season_id，便于运维按赛季检索整条编排
            LOG_ERROR("[season-reset] season={} step={} FAILED: {}", season_id, step, step_error);
            return false;
        }

        progress.last_completed_step = step;
        progress.state = (step == kLastStep) ? "completed" : "running";
        SeasonReset::SaveProgress(season_id, progress);
        LOG_INFO("[season-reset] season={} step={} ok", season_id, step);
    }

    LOG_INFO("[season-reset] season={} 全部 9 步完成", season_id);
    return true;
}

bool SeasonResetOrchestrator::RunStep(uint32_t season_id, uint32_t step, std::string& error)
{
    switch (step)
    {
    case kStepFreezeSeason:
        return FreezeSeason(season_id, error);
    case kStepSnapshotRanking:
        return SnapshotRanking(season_id, error);
    case kStepRewardClaims:
        return GenerateRewardClaims(season_id, error);
    case kStepCharacterGrowth:
    case kStepSkillSystem:
    case kStepItem:
    case kStepResonance:
    case kStepTowerClimb:
        return ResetPlayers(season_id, step, error);
    case kStepOpenNextSeason:
        return OpenNextSeason(season_id, error);
    default:
        error = "未知步骤";
        return false;
    }
}

bool SeasonResetOrchestrator::FreezeSeason(uint32_t season_id, std::string& error)
{
    auto guard = SeasonReset::BeginSeasonStep(season_id, kStepFreezeSeason);
    if (guard.already_done)
    {
        return true;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        error = "数据库不可用";
        return false;
    }

    // 冻结写入口：状态置为结算中，赛季积分记录标记 reset_state=1
    SeasonManager::Instance().SetSeasonState(season_id, 3);
    const std::string sql = "UPDATE season_points SET reset_state=1 WHERE season_id=" +
                            std::to_string(season_id) + " AND reset_state=0";
    if (!conn->Execute(sql))
    {
        error = "冻结赛季写入口失败";
        return false;
    }

    SeasonReset::Finish(0, season_id, kStepFreezeSeason, "frozen=1");
    return true;
}

bool SeasonResetOrchestrator::SnapshotRanking(uint32_t season_id, std::string& error)
{
    auto guard = SeasonReset::BeginSeasonStep(season_id, kStepSnapshotRanking);
    if (guard.already_done)
    {
        return true;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        error = "数据库不可用";
        return false;
    }

    // 按积分倒序，同分按 steam_id 稳定排序，写入 rank_no
    const std::string select = "SELECT steam_id FROM season_points WHERE season_id=" +
                               std::to_string(season_id) + " ORDER BY points DESC, steam_id ASC";
    if (!conn->Query(select))
    {
        error = "读取赛季参与者失败";
        return false;
    }

    std::vector<uint64_t> players;
    while (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        if (row && row[0]) players.push_back(std::strtoull(row[0], nullptr, 10));
    }
    conn->FreeResult();

    if (!conn->Execute("START TRANSACTION"))
    {
        error = "开启事务失败";
        return false;
    }

    uint32_t rank = 0;
    for (uint64_t steam_id : players)
    {
        ++rank;
        const std::string update = "UPDATE season_points SET rank_no=" + std::to_string(rank) +
                                   ", update_time=" + std::to_string(Now()) +
                                   " WHERE steam_id=" + std::to_string(steam_id) +
                                   " AND season_id=" + std::to_string(season_id);
        if (!conn->Execute(update))
        {
            conn->Execute("ROLLBACK");
            error = "写入排名失败";
            return false;
        }
    }

    if (!conn->Execute("COMMIT"))
    {
        error = "提交排名快照失败";
        return false;
    }

    SeasonReset::Finish(0, season_id, kStepSnapshotRanking,
                        "participants=" + std::to_string(players.size()));
    return true;
}

bool SeasonResetOrchestrator::GenerateRewardClaims(uint32_t season_id, std::string& error)
{
    auto guard = SeasonReset::BeginSeasonStep(season_id, kStepRewardClaims);
    if (guard.already_done)
    {
        return true;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        error = "数据库不可用";
        return false;
    }

    const std::string select = "SELECT steam_id, rank_no FROM season_points WHERE season_id=" +
                               std::to_string(season_id) + " AND rank_no>0 ORDER BY rank_no ASC";
    if (!conn->Query(select))
    {
        error = "读取排名失败";
        return false;
    }

    std::vector<std::pair<uint64_t, uint32_t>> ranked;
    while (conn->NextRow())
    {
        MYSQL_ROW row = conn->GetRow();
        if (!row || !row[0]) continue;
        ranked.emplace_back(std::strtoull(row[0], nullptr, 10),
                            static_cast<uint32_t>(std::strtoul(row[1] ? row[1] : "0", nullptr, 10)));
    }
    conn->FreeResult();

    const auto tiers = LoadRewardTiers();
    uint32_t created = 0;
    const uint32_t now = Now();
    for (const auto& [steam_id, rank] : ranked)
    {
        const RewardTier* tier = MatchTier(tiers, rank);
        if (tier == nullptr) continue;

        std::ostringstream sql;
        sql << "INSERT IGNORE INTO season_reward_claims (steam_id, season_id, reward_id, reward_type,"
               " claim_state, create_time, update_time) VALUES ("
            << steam_id << "," << season_id << "," << tier->reward_id << "," << tier->reward_type
            << ",0," << now << "," << now << ")";
        if (!conn->Execute(sql.str()))
        {
            error = "生成领奖单失败";
            return false;
        }
        created += conn->GetAffectedRows();
    }

    SeasonReset::Finish(0, season_id, kStepRewardClaims, "claims=" + std::to_string(created));
    return true;
}

bool SeasonResetOrchestrator::ResetPlayers(uint32_t season_id, uint32_t step, std::string& error)
{
    const std::vector<uint64_t> participants = LoadParticipants(season_id);
    if (participants.empty())
    {
        LOG_WARN("[season-reset] season={} 无参与者，第 {} 步直接完成", season_id, step);
        return true;
    }

    uint32_t index = 0;
    for (uint64_t steam_id : participants)
    {
        ++index;
        grpc::Status status;

        if (step == kStepCharacterGrowth)
        {
            auto channel = ChannelFor("CharacterGrowthService");
            if (!channel)
            {
                error = "未配置 CharacterGrowthService 地址";
                return false;
            }
            auto context = MakeContext(steam_id);
            ::CharacterGrowthService::ResetSeasonDataRequest request;
            ::CharacterGrowthService::ResetSeasonDataResponse response;
            request.set_steam_id(steam_id);
            request.set_season_id(season_id);
            request.set_step(step);
            status = ::CharacterGrowthService::CharacterGrowthService::NewStub(channel)->ResetSeasonData(
                context.get(), request, &response);
            if (status.ok() && response.error_code() != ErrorCode::SUCCESS &&
                response.error_code() != ErrorCode::RESOURCE_NOT_FOUND)
            {
                error = "steam_id=" + std::to_string(steam_id) + " 返回错误码 " +
                        std::to_string(response.error_code());
                return false;
            }
        }
        else if (step == kStepSkillSystem)
        {
            auto channel = ChannelFor("SkillSystemService");
            if (!channel)
            {
                error = "未配置 SkillSystemService 地址";
                return false;
            }
            auto context = MakeContext(steam_id);
            ::SkillSystemService::ResetSeasonSkillsRequest request;
            ::SkillSystemService::ResetSeasonSkillsResponse response;
            request.set_steam_id(steam_id);
            request.set_season_id(season_id);
            request.set_step(step);
            status = ::SkillSystemService::SkillSystemService::NewStub(channel)->ResetSeasonSkills(
                context.get(), request, &response);
            if (status.ok() && response.error_code() != ErrorCode::SUCCESS &&
                response.error_code() != ErrorCode::RESOURCE_NOT_FOUND)
            {
                error = "steam_id=" + std::to_string(steam_id) + " 返回错误码 " +
                        std::to_string(response.error_code());
                return false;
            }
        }
        else if (step == kStepItem)
        {
            auto channel = ChannelFor("ItemService");
            if (!channel)
            {
                error = "未配置 ItemService 地址";
                return false;
            }
            auto context = MakeContext(steam_id);
            ::ItemService::ResetSeasonInventoryRequest request;
            ::ItemService::ResetSeasonInventoryResponse response;
            request.set_steam_id(steam_id);
            request.set_season_id(season_id);
            request.set_step(step);
            status = ::ItemService::ItemService::NewStub(channel)->ResetSeasonInventory(
                context.get(), request, &response);
            if (status.ok() && response.error_code() != ErrorCode::SUCCESS &&
                response.error_code() != ErrorCode::RESOURCE_NOT_FOUND)
            {
                error = "steam_id=" + std::to_string(steam_id) + " 返回错误码 " +
                        std::to_string(response.error_code());
                return false;
            }
        }
        else if (step == kStepResonance)
        {
            auto channel = ChannelFor("SkillResonanceService");
            if (!channel)
            {
                error = "未配置 SkillResonanceService 地址";
                return false;
            }
            auto context = MakeContext(steam_id);
            ::SkillResonanceService::ResetSeasonCodexRequest request;
            ::SkillResonanceService::ResetSeasonCodexResponse response;
            request.set_steam_id(steam_id);
            request.set_season_id(season_id);
            request.set_step(step);
            status = ::SkillResonanceService::SkillResonanceService::NewStub(channel)->ResetSeasonCodex(
                context.get(), request, &response);
            if (status.ok() && response.error_code() != ErrorCode::SUCCESS &&
                response.error_code() != ErrorCode::RESOURCE_NOT_FOUND)
            {
                error = "steam_id=" + std::to_string(steam_id) + " 返回错误码 " +
                        std::to_string(response.error_code());
                return false;
            }
        }
        else
        {
            auto channel = ChannelFor("TowerClimbService");
            if (!channel)
            {
                error = "未配置 TowerClimbService 地址";
                return false;
            }
            auto context = MakeContext(steam_id);
            ::TowerClimbService::ResetSeasonProgressRequest request;
            ::TowerClimbService::ResetSeasonProgressResponse response;
            request.set_steam_id(steam_id);
            request.set_season_id(season_id);
            request.set_step(step);
            status = ::TowerClimbService::TowerClimbService::NewStub(channel)->ResetSeasonProgress(
                context.get(), request, &response);
            if (status.ok() && response.error_code() != ErrorCode::SUCCESS &&
                response.error_code() != ErrorCode::RESOURCE_NOT_FOUND)
            {
                error = "steam_id=" + std::to_string(steam_id) + " 返回错误码 " +
                        std::to_string(response.error_code());
                return false;
            }
        }

        if (!status.ok())
        {
            error = "steam_id=" + std::to_string(steam_id) + " 调用失败(" +
                    std::to_string(static_cast<int>(status.error_code())) + "): " + status.error_message();
            return false;
        }

        if (index % 5000 == 0)
        {
            LOG_INFO("[season-reset] season={} step={} 已处理 {}/{}", season_id, step, index,
                     participants.size());
        }
    }

    return true;
}

bool SeasonResetOrchestrator::OpenNextSeason(uint32_t season_id, std::string& error)
{
    auto guard = SeasonReset::BeginSeasonStep(season_id, kStepOpenNextSeason);
    if (guard.already_done)
    {
        return true;
    }

    uint32_t next_season = ConfigManager::Instance().GetUint32("season", "next_season_id", 0);
    if (next_season <= season_id)
    {
        next_season = season_id + 1;
    }

    DBConnectionPtr conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        error = "数据库不可用";
        return false;
    }

    const uint32_t initial_points = ConfigManager::Instance().GetUint32("season", "initial_points", 0);
    const uint32_t now = Now();
    std::ostringstream sql;
    sql << "INSERT IGNORE INTO season_points (steam_id, season_id, points, daily_points, weekly_points,"
           " rank_no, peak_level, highest_floor, reset_state, update_time) SELECT steam_id, "
        << next_season << "," << initial_points << ",0,0,0,0,0,0," << now
        << " FROM season_points WHERE season_id=" << season_id;
    if (!conn->Execute(sql.str()))
    {
        error = "初始化新赛季积分记录失败";
        return false;
    }

    SeasonManager::Instance().SetSeasonState(season_id, 4);
    SeasonManager::Instance().SetSeasonState(next_season, 1);
    SeasonManager::Instance().SetCurrentSeasonId(next_season);

    SeasonReset::Finish(0, season_id, kStepOpenNextSeason, "next_season=" + std::to_string(next_season));
    LOG_INFO("[season-reset] season={} 已重置，新赛季 {} 开启", season_id, next_season);
    return true;
}
