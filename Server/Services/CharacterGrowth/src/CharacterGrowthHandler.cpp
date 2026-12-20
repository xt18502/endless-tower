#include "CharacterGrowthHandler.h"
#include "LevelManager.h"
#include "../../../Common/include/ConfigManager.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/RedisPool.h"
#include "../../../Common/include/TimeUtil.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <sstream>

namespace
{
    constexpr uint32_t kDefaultCacheTtlSeconds = 2 * 3600;

    nlohmann::json ToJson(const PlayerCharacterData& data)
    {
        return nlohmann::json{
            {"steam_id", data.steam_id},
            {"base_level", data.base_level},
            {"season_level", data.season_level},
            {"available_points", data.available_points},
            {"strength", data.strength},
            {"agility", data.agility},
            {"intelligence", data.intelligence},
            {"constitution", data.constitution},
            {"total_attribute_points", data.total_attribute_points},
            {"last_update_time", data.last_update_time},
        };
    }

    std::shared_ptr<PlayerCharacterData> FromJson(const std::string& payload)
    {
        try
        {
            const auto record = nlohmann::json::parse(payload);
            auto data = std::make_shared<PlayerCharacterData>();
            data->steam_id = record.value("steam_id", static_cast<uint64_t>(0));
            data->base_level = record.value("base_level", 1u);
            data->season_level = record.value("season_level", 0u);
            data->available_points = record.value("available_points", 0u);
            data->strength = record.value("strength", 0u);
            data->agility = record.value("agility", 0u);
            data->intelligence = record.value("intelligence", 0u);
            data->constitution = record.value("constitution", 0u);
            data->total_attribute_points = record.value("total_attribute_points", 0u);
            data->last_update_time = record.value("last_update_time", static_cast<uint64_t>(0));
            return data;
        }
        catch (const std::exception&)
        {
            // 缓存脏数据按未命中处理
            return nullptr;
        }
    }
} // namespace

CharacterGrowthHandler& CharacterGrowthHandler::Instance()
{
    static CharacterGrowthHandler instance;
    return instance;
}

bool CharacterGrowthHandler::Initialize()
{
    std::lock_guard<std::mutex> lock(init_mutex_);
    if (initialized_) return true;
    initialized_ = true;
    LOG_INFO("CharacterGrowthHandler initialized (cache-aside, ttl={}s)", CacheTtlSeconds());
    return true;
}

void CharacterGrowthHandler::Shutdown()
{
    LOG_INFO("CharacterGrowthHandler shutdown");
}

std::shared_ptr<PlayerCharacterData> CharacterGrowthHandler::GetPlayerData(uint64_t steam_id)
{
    auto cached = LoadFromCache(steam_id);
    if (cached)
    {
        return cached;
    }

    auto data = LoadFromDatabase(steam_id);
    if (data && RedisPool::Instance().IsInitialized())
    {
        try
        {
            RedisPool::Instance().Set(GetCacheKey(steam_id), ToJson(*data).dump(),
                                      std::chrono::seconds(CacheTtlSeconds()));
        }
        catch (const std::exception& e)
        {
            LOG_WARN("角色缓存回填失败: steam_id={} {}", steam_id, e.what());
        }
    }
    return data;
}

std::shared_ptr<PlayerCharacterData> CharacterGrowthHandler::EnsurePlayer(uint64_t steam_id)
{
    auto data = GetPlayerData(steam_id);
    if (data)
    {
        return data;
    }

    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return nullptr;

    // 契约没有建号接口：首次访问自动建档，1 级、0 属性点（满级累计 495 点见 LevelManager）
    std::ostringstream sql;
    sql << "INSERT IGNORE INTO player_character (steam_id, base_level, season_level, available_points, "
        << "strength, agility, intelligence, constitution, total_attribute_points, last_update_time) "
        << "VALUES (" << steam_id << ", 1, 0, 0, 0, 0, 0, 0, 0, " << TimeUtil::NowSeconds() << ")";
    const bool created = db->Execute(sql.str());
    const uint64_t affected = db->GetAffectedRows();
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (!created)
    {
        LOG_ERROR("自动建档失败: steam_id={}", steam_id);
        return nullptr;
    }
    if (affected > 0)
    {
        LOG_INFO("首次访问自动建档: steam_id={} level=1", steam_id);
    }

    // 建档后走一次正常读路径，让 cache-aside 回填缓存
    return GetPlayerData(steam_id);
}

bool CharacterGrowthHandler::SavePlayerData(const PlayerCharacterData& data)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return false;

    std::ostringstream sql;
    sql << "INSERT INTO player_character (steam_id, base_level, season_level, available_points, "
        << "strength, agility, intelligence, constitution, total_attribute_points, last_update_time) "
        << "VALUES (" << data.steam_id << ", " << data.base_level << ", " << data.season_level << ", "
        << data.available_points << ", " << data.strength << ", " << data.agility << ", "
        << data.intelligence << ", " << data.constitution << ", " << data.total_attribute_points
        << ", " << data.last_update_time << ") ON DUPLICATE KEY UPDATE "
        << "base_level=" << data.base_level << ", season_level=" << data.season_level
        << ", available_points=" << data.available_points << ", strength=" << data.strength
        << ", agility=" << data.agility << ", intelligence=" << data.intelligence
        << ", constitution=" << data.constitution << ", total_attribute_points=" << data.total_attribute_points
        << ", last_update_time=" << data.last_update_time;

    const bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (success)
    {
        // 删除而不是更新：并发写时避免旧值被回填
        InvalidateCache(data.steam_id);
    }
    return success;
}

bool CharacterGrowthHandler::AllocateAttribute(uint64_t steam_id, const std::string& attribute_type,
                                               uint32_t points)
{
    auto data = EnsurePlayer(steam_id);
    if (!data || points == 0 || data->available_points < points)
    {
        return false;
    }

    if (attribute_type == "strength")
        data->strength += points;
    else if (attribute_type == "agility")
        data->agility += points;
    else if (attribute_type == "intelligence")
        data->intelligence += points;
    else if (attribute_type == "constitution")
        data->constitution += points;
    else
        return false;

    data->available_points -= points;
    data->total_attribute_points += points;
    data->last_update_time = TimeUtil::NowSeconds();

    return SavePlayerData(*data);
}

bool CharacterGrowthHandler::ResetAttribute(uint64_t steam_id)
{
    auto data = EnsurePlayer(steam_id);
    if (!data) return false;

    // 天然幂等：第二次调用时 total_attribute_points 已为 0，不会再增加可用点
    if (data->total_attribute_points == 0)
    {
        return true;
    }

    data->available_points += data->total_attribute_points;
    data->strength = 0;
    data->agility = 0;
    data->intelligence = 0;
    data->constitution = 0;
    data->total_attribute_points = 0;
    data->last_update_time = TimeUtil::NowSeconds();

    return SavePlayerData(*data);
}

std::shared_ptr<PlayerCharacterData> CharacterGrowthHandler::LoadFromDatabase(uint64_t steam_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return nullptr;

    std::ostringstream sql;
    sql << "SELECT steam_id, base_level, season_level, available_points, "
        << "strength, agility, intelligence, constitution, total_attribute_points, last_update_time "
        << "FROM player_character WHERE steam_id = " << steam_id;

    std::shared_ptr<PlayerCharacterData> data;
    if (db->Query(sql.str()) && db->NextRow())
    {
        MYSQL_ROW row = db->GetRow();
        if (row != nullptr)
        {
            data = std::make_shared<PlayerCharacterData>();
            data->steam_id = std::stoull(row[0]);
            data->base_level = static_cast<uint32_t>(std::stoul(row[1]));
            data->season_level = static_cast<uint32_t>(std::stoul(row[2]));
            data->available_points = static_cast<uint32_t>(std::stoul(row[3]));
            data->strength = static_cast<uint32_t>(std::stoul(row[4]));
            data->agility = static_cast<uint32_t>(std::stoul(row[5]));
            data->intelligence = static_cast<uint32_t>(std::stoul(row[6]));
            data->constitution = static_cast<uint32_t>(std::stoul(row[7]));
            data->total_attribute_points = static_cast<uint32_t>(std::stoul(row[8]));
            data->last_update_time = std::stoull(row[9]);
        }
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return data;
}

std::shared_ptr<PlayerCharacterData> CharacterGrowthHandler::LoadFromCache(uint64_t steam_id)
{
    if (!RedisPool::Instance().IsInitialized())
    {
        return nullptr;
    }

    try
    {
        auto cached = RedisPool::Instance().Get(GetCacheKey(steam_id));
        if (!cached.has_value())
        {
            return nullptr;
        }
        auto data = FromJson(*cached);
        if (data)
        {
            LOG_INFO("角色缓存命中: steam_id={}", steam_id);
        }
        return data;
    }
    catch (const std::exception& e)
    {
        LOG_WARN("角色缓存读取失败: steam_id={} {}", steam_id, e.what());
        return nullptr;
    }
}

void CharacterGrowthHandler::InvalidateCache(uint64_t steam_id)
{
    if (!RedisPool::Instance().IsInitialized())
    {
        return;
    }
    try
    {
        RedisPool::Instance().Del(GetCacheKey(steam_id));
    }
    catch (const std::exception& e)
    {
        LOG_WARN("角色缓存失效失败: steam_id={} {}", steam_id, e.what());
    }
}

uint32_t CharacterGrowthHandler::CacheTtlSeconds() const
{
    return ConfigManager::Instance().GetUint32("character_growth", "cache_ttl_seconds",
                                               kDefaultCacheTtlSeconds);
}

std::string CharacterGrowthHandler::GetCacheKey(uint64_t steam_id)
{
    return "cache:player_character:" + std::to_string(steam_id);
}
