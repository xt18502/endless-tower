#include "CombatServiceImpl.h"

#include "TowerGenerator.h"
#include "TowerProgressManager.h"

#include "ConfigManager.h"
#include "ErrorCode.h"
#include "IdempotencyStore.h"
#include "Logger.h"
#include "RedisPool.h"
#include "SteamIdentity.h"
#include "TimeUtil.h"

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <random>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t kDefaultCombatTtlSeconds = 1800;
    constexpr uint32_t kDefaultSettlementTtlSeconds = 1800;
    constexpr uint32_t kDefaultMinDurationMs = 3000;
    constexpr uint64_t kDefaultMaxDamagePerSecond = 100000;

    std::string CombatKey(const std::string& combat_id)
    {
        return "tower:combat:" + combat_id;
    }

    std::string ActiveCombatKey(uint64_t steam_id, uint32_t floor_number)
    {
        return "tower:combat:active:" + std::to_string(steam_id) + ":" + std::to_string(floor_number);
    }

    std::string SettlementRecordKey(const std::string& settlement_id)
    {
        return "tower:settlement:" + settlement_id;
    }

    std::string LayoutKey(uint64_t steam_id, uint32_t floor_number)
    {
        return "tower:layout:" + std::to_string(steam_id) + ":" + std::to_string(floor_number);
    }

    std::string ParamsKey(uint64_t steam_id, uint32_t floor_number)
    {
        return "tower:params:" + std::to_string(steam_id) + ":" + std::to_string(floor_number);
    }

    uint32_t CombatTtlSeconds()
    {
        return ConfigManager::Instance().GetUint32("combat", "ttl_seconds", kDefaultCombatTtlSeconds);
    }

    uint32_t SettlementTtlSeconds()
    {
        return ConfigManager::Instance().GetUint32("combat", "settlement_ttl_seconds",
                                                   kDefaultSettlementTtlSeconds);
    }

    uint32_t MinDurationMs()
    {
        return ConfigManager::Instance().GetUint32("combat", "min_duration_ms", kDefaultMinDurationMs);
    }

    uint64_t MaxDamage(uint32_t duration_ms)
    {
        const uint64_t dps = ConfigManager::Instance().GetUint32(
            "combat", "max_damage_per_second", static_cast<uint32_t>(kDefaultMaxDamagePerSecond));
        const uint64_t seconds = duration_ms >= 1000 ? duration_ms / 1000 : 1;
        return dps * seconds;
    }

    // UUIDv4：随机 128 位，版本/变体位按 RFC 4122 置位；不可猜测，客户端无法伪造
    std::string Uuid4()
    {
        static thread_local std::mt19937_64 generator(std::random_device{}());
        std::uniform_int_distribution<int> distribution(0, 255);

        std::array<uint8_t, 16> bytes{};
        for (auto& byte : bytes)
        {
            byte = static_cast<uint8_t>(distribution(generator));
        }
        bytes[6] = static_cast<uint8_t>((bytes[6] & 0x0F) | 0x40);
        bytes[8] = static_cast<uint8_t>((bytes[8] & 0x3F) | 0x80);

        char text[37];
        std::snprintf(text, sizeof(text),
                      "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                      bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
                      bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14],
                      bytes[15]);
        return std::string(text);
    }

    bool ParseJson(const std::string& raw, nlohmann::json& out)
    {
        out = nlohmann::json::parse(raw, nullptr, false);
        return !out.is_discarded() && out.is_object();
    }
} // namespace

grpc::Status CombatServiceImpl::BeginCombat(grpc::ServerContext* context,
                                            const ::CombatService::BeginCombatRequest* request,
                                            ::CombatService::BeginCombatResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t floor_number = request->floor_number();

    LOG_INFO("BeginCombat request: steam_id={}, floor={}, seed={}, pcg_version={}", steam_id, floor_number,
             request->floor_seed(), request->pcg_version());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (floor_number == 0 || request->floor_seed() == 0 || request->params_digest().empty())
    {
        response->set_error_code(ErrorCode::COMBAT_PARAM_MISMATCH);
        return grpc::Status::OK;
    }

    if (!RedisPool::Instance().IsInitialized())
    {
        response->set_error_code(ErrorCode::REDIS_ERROR);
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

    if (request->floor_seed() != TowerGenerator::FloorSeed(floor_number))
    {
        LOG_WARN("BeginCombat 种子不一致: steam_id={} floor={} client={} expected={}", steam_id,
                 floor_number, request->floor_seed(), TowerGenerator::FloorSeed(floor_number));
        response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
        return grpc::Status::OK;
    }

    // 必须先 GenerateFloor + ReportFloorLayout：参数摘要与布局摘要都在 30 分钟窗口内
    auto cached_params = RedisPool::Instance().Get(ParamsKey(steam_id, floor_number));
    if (!cached_params.has_value())
    {
        response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
        return grpc::Status::OK;
    }
    if (*cached_params != request->params_digest())
    {
        LOG_WARN("BeginCombat 参数摘要不一致: steam_id={} floor={}", steam_id, floor_number);
        response->set_error_code(ErrorCode::COMBAT_PARAM_MISMATCH);
        return grpc::Status::OK;
    }

    auto layout_raw = RedisPool::Instance().Get(LayoutKey(steam_id, floor_number));
    nlohmann::json layout;
    if (!layout_raw.has_value() || !ParseJson(*layout_raw, layout) || !layout.contains("layout_digest"))
    {
        response->set_error_code(ErrorCode::FLOOR_SEED_EXPIRED);
        return grpc::Status::OK;
    }

    // 同层只允许一场进行中的战斗，避免并行刷结算
    if (RedisPool::Instance().Exists(ActiveCombatKey(steam_id, floor_number)))
    {
        response->set_error_code(ErrorCode::COMBAT_IN_PROGRESS);
        return grpc::Status::OK;
    }

    const uint32_t ttl = CombatTtlSeconds();
    const uint64_t now = TimeUtil::NowSeconds();
    const std::string combat_id = Uuid4();

    nlohmann::json record;
    record["steam_id"] = std::to_string(steam_id);
    record["floor"] = floor_number;
    record["seed"] = request->floor_seed();
    record["params_digest"] = request->params_digest();
    record["layout_digest"] = layout.value("layout_digest", std::string());
    record["pcg_version"] = request->pcg_version();
    record["difficulty"] = request->difficulty();
    record["created_at"] = now;
    record["expire_at"] = now + ttl;
    record["status"] = "active";

    RedisPool::Instance().Set(CombatKey(combat_id), record.dump(), std::chrono::seconds(ttl));
    RedisPool::Instance().Set(ActiveCombatKey(steam_id, floor_number), combat_id, std::chrono::seconds(ttl));

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_combat_id(combat_id);
    response->set_expire_at(now + ttl);
    response->set_server_time(now);

    LOG_INFO("BeginCombat: steam_id={} floor={} combat_id={} expire_at={}", steam_id, floor_number,
             combat_id, now + ttl);
    return grpc::Status::OK;
}

grpc::Status CombatServiceImpl::SubmitCombatResult(
    grpc::ServerContext* context, const ::CombatService::SubmitCombatResultRequest* request,
    ::CombatService::SubmitCombatResultResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const uint32_t floor_number = request->floor_number();
    const std::string& combat_id = request->combat_id();

    LOG_INFO("SubmitCombatResult request: steam_id={}, floor={}, combat_id={}, victory={}, duration={}ms",
             steam_id, floor_number, combat_id, request->victory(), request->duration_ms());

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (combat_id.empty() || floor_number == 0)
    {
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }
    if (!RedisPool::Instance().IsInitialized())
    {
        response->set_error_code(ErrorCode::REDIS_ERROR);
        return grpc::Status::OK;
    }

    // 同一 combat_id 串行处理：重复提交返回同一 settlement_id
    auto lock = IdempotencyStore::LockKey("combat:submit:" + combat_id);

    auto raw = RedisPool::Instance().Get(CombatKey(combat_id));
    nlohmann::json record;
    if (!raw.has_value() || !ParseJson(*raw, record))
    {
        LOG_WARN("SubmitCombatResult 未找到战斗: combat_id={}", combat_id);
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    if (record.value("steam_id", std::string()) != std::to_string(steam_id) ||
        record.value("floor", 0u) != floor_number)
    {
        LOG_WARN("SubmitCombatResult 战斗与玩家/层号不匹配: combat_id={} steam_id={} floor={}", combat_id,
                 steam_id, floor_number);
        response->set_error_code(ErrorCode::COMBAT_PARAM_MISMATCH);
        return grpc::Status::OK;
    }
    if (record.value("seed", 0u) != request->floor_seed())
    {
        response->set_error_code(ErrorCode::COMBAT_PARAM_MISMATCH);
        return grpc::Status::OK;
    }

    // 幂等：已结算过的战斗直接回放，不再生成新凭据
    if (record.value("status", std::string()) == "settled")
    {
        const std::string settlement_id = record.value("settlement_id", std::string());
        auto settlement_raw = RedisPool::Instance().Get(SettlementRecordKey(settlement_id));
        nlohmann::json settlement;
        if (settlement_raw.has_value() && ParseJson(*settlement_raw, settlement))
        {
            response->set_error_code(ErrorCode::SUCCESS);
            response->set_settlement_id(settlement_id);
            response->set_exp_reward(settlement.value("exp", 0u));
            response->set_currency_reward(settlement.value("gold", 0u));
            for (uint32_t item_id : settlement.value("items", std::vector<uint32_t>{}))
            {
                auto* item = response->add_items();
                item->set_item_id(item_id);
                item->set_count(1);
                item->set_bound(false);
            }
            response->set_floor_advanced(settlement.value("consumed", false));
            response->set_new_floor(record.value("floor", 0u) + 1);
            LOG_INFO("SubmitCombatResult 幂等命中: combat_id={} settlement_id={}", combat_id, settlement_id);
            return grpc::Status::OK;
        }
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    if (!request->victory())
    {
        // 战败不产出结算凭据；战斗记录保持到 TTL 自然过期
        LOG_INFO("SubmitCombatResult 未胜利，不产出 settlement: combat_id={}", combat_id);
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    const uint32_t min_duration = MinDurationMs();
    if (request->duration_ms() < min_duration)
    {
        LOG_WARN("SubmitCombatResult 时长异常: combat_id={} duration={}ms < {}", combat_id,
                 request->duration_ms(), min_duration);
        response->set_error_code(ErrorCode::COMBAT_DURATION_ABNORMAL);
        return grpc::Status::OK;
    }
    if (request->damage_dealt() > MaxDamage(request->duration_ms()))
    {
        LOG_WARN("SubmitCombatResult 伤害异常: combat_id={} damage={} duration={}ms", combat_id,
                 request->damage_dealt(), request->duration_ms());
        response->set_error_code(ErrorCode::COMBAT_DAMAGE_ABNORMAL);
        return grpc::Status::OK;
    }
    if (request->layout_digest() != record.value("layout_digest", std::string()))
    {
        LOG_WARN("SubmitCombatResult 布局摘要不一致: combat_id={}", combat_id);
        response->set_error_code(ErrorCode::COMBAT_LAYOUT_MISMATCH);
        return grpc::Status::OK;
    }

    auto progress = TowerProgressManager::Instance().GetProgress(steam_id);
    if (!progress)
    {
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    // 首通 = 非回溯且该层尚未通关；回溯不发金币/道具/经验
    const bool first_clear = !request->is_retry() && floor_number > progress->highest_floor;
    const uint32_t gold = first_clear
                              ? ConfigManager::Instance().GetUint32("tower", "gold_per_floor", 50) *
                                    floor_number
                              : 0;
    const uint32_t exp = first_clear
                             ? ConfigManager::Instance().GetUint32("tower", "exp_per_floor", 100) *
                                   floor_number
                             : 0;

    std::vector<uint32_t> items;
    if (first_clear)
    {
        const FloorType type = TowerGenerator::Instance().GetFloorType(floor_number);
        if (type == FloorType::Boss)
        {
            items.push_back(9001);
        }
        else if (type == FloorType::Elite)
        {
            items.push_back(9002);
        }
    }

    const std::string settlement_id = Uuid4();
    const uint32_t settlement_ttl = SettlementTtlSeconds();
    const uint64_t now = TimeUtil::NowSeconds();

    nlohmann::json settlement;
    settlement["steam_id"] = std::to_string(steam_id);
    settlement["floor"] = floor_number;
    settlement["gold"] = gold;
    settlement["exp"] = exp;
    settlement["items"] = items;
    settlement["retry"] = request->is_retry();
    settlement["consumed"] = false;
    settlement["combat_id"] = combat_id;
    settlement["created_at"] = now;

    if (!RedisPool::Instance().Set(SettlementRecordKey(settlement_id), settlement.dump(),
                                   std::chrono::seconds(settlement_ttl)))
    {
        response->set_error_code(ErrorCode::REDIS_ERROR);
        return grpc::Status::OK;
    }

    record["status"] = "settled";
    record["settlement_id"] = settlement_id;
    record["settled_at"] = now;
    RedisPool::Instance().Set(CombatKey(combat_id), record.dump(), std::chrono::seconds(CombatTtlSeconds()));
    RedisPool::Instance().Del(ActiveCombatKey(steam_id, floor_number));

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_settlement_id(settlement_id);
    response->set_exp_reward(exp);
    response->set_currency_reward(gold);
    for (uint32_t item_id : items)
    {
        auto* item = response->add_items();
        item->set_item_id(item_id);
        item->set_count(1);
        item->set_bound(false);
    }
    response->set_floor_advanced(false);
    response->set_new_floor(floor_number + 1);
    response->set_suspicious(false);

    LOG_INFO("SubmitCombatResult: steam_id={} floor={} settlement_id={} gold={} exp={} items={}", steam_id,
             floor_number, settlement_id, gold, exp, items.size());
    return grpc::Status::OK;
}

grpc::Status CombatServiceImpl::GetCombatSettlement(
    grpc::ServerContext* context, const ::CombatService::GetCombatSettlementRequest* request,
    ::CombatService::GetCombatSettlementResponse* response)
{
    const uint64_t steam_id = request->steam_id();
    const std::string& settlement_id = request->settlement_id();

    LOG_INFO("GetCombatSettlement request: steam_id={}, settlement_id={}", steam_id, settlement_id);

    grpc::Status identity = SteamIdentity::VerifySteamId(context, steam_id);
    if (!identity.ok()) return identity;

    if (settlement_id.empty() || !RedisPool::Instance().IsInitialized())
    {
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    auto raw = RedisPool::Instance().Get(SettlementRecordKey(settlement_id));
    nlohmann::json settlement;
    if (!raw.has_value() || !ParseJson(*raw, settlement) ||
        settlement.value("steam_id", std::string()) != std::to_string(steam_id))
    {
        response->set_error_code(ErrorCode::SETTLEMENT_INVALID);
        return grpc::Status::OK;
    }

    const bool consumed = settlement.value("consumed", false);
    auto* detail = response->mutable_settlement();
    detail->set_error_code(ErrorCode::SUCCESS);
    detail->set_settlement_id(settlement_id);
    detail->set_exp_reward(settlement.value("exp", 0u));
    detail->set_currency_reward(settlement.value("gold", 0u));
    const uint32_t floor_number = settlement.value("floor", 0u);
    detail->set_new_floor(floor_number + 1);
    detail->set_floor_advanced(consumed);
    for (uint32_t item_id : settlement.value("items", std::vector<uint32_t>{}))
    {
        auto* item = detail->add_items();
        item->set_item_id(item_id);
        item->set_count(1);
        item->set_bound(false);
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_settle_state(0);  // 0 已结算（consumed 字段表示是否已被 CompleteFloor 消费）
    return grpc::Status::OK;
}
