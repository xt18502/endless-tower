#include "CharacterGrowthHandler.h"
#include "LevelManager.h"
#include "AttributeManager.h"
#include "../../../Common/include/Logger.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/RedisPool.h"
#include <chrono>
#include <sstream>

CharacterGrowthHandler& CharacterGrowthHandler::Instance()
{
    static CharacterGrowthHandler instance;
    return instance;
}

bool CharacterGrowthHandler::Initialize()
{
    LOG_INFO("CharacterGrowthHandler initialized");
    return true;
}

void CharacterGrowthHandler::Shutdown()
{
    std::lock_guard<std::mutex> lock(cache_mutex_);
    player_data_cache_.clear();
    LOG_INFO("CharacterGrowthHandler shutdown");
}

std::shared_ptr<PlayerCharacterData> CharacterGrowthHandler::GetPlayerData(uint64_t steam_id)
{
    {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        auto it = player_data_cache_.find(steam_id);
        if (it != player_data_cache_.end())
        {
            return it->second;
        }
    }

    auto player_data = LoadFromCache(steam_id);
    if (!player_data)
    {
        player_data = LoadFromDatabase(steam_id);
    }

    if (player_data)
    {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        player_data_cache_[steam_id] = player_data;
    }

    return player_data;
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

    bool success = db->Execute(sql.str());
    DatabasePool::Instance().ReturnConnection(std::move(db));

    if (success)
    {
        RedisPool::Instance().Del(GetCacheKey(data.steam_id));
    }

    return success;
}

bool CharacterGrowthHandler::UpdateLevel(uint64_t steam_id, uint32_t new_level)
{
    auto player_data = GetPlayerData(steam_id);
    if (!player_data) return false;

    player_data->base_level = new_level;
    player_data->available_points += LevelManager::Instance().GetAvailablePoints(new_level);
    player_data->last_update_time = GetCurrentTimestamp();

    return SavePlayerData(*player_data);
}

bool CharacterGrowthHandler::AllocateAttribute(uint64_t steam_id, const std::string& attribute_type, uint32_t points)
{
    auto player_data = GetPlayerData(steam_id);
    if (!player_data) return false;

    if (player_data->available_points < points) return false;

    if (attribute_type == "strength")
        player_data->strength += points;
    else if (attribute_type == "agility")
        player_data->agility += points;
    else if (attribute_type == "intelligence")
        player_data->intelligence += points;
    else if (attribute_type == "constitution")
        player_data->constitution += points;
    else
        return false;

    player_data->available_points -= points;
    player_data->total_attribute_points += points;
    player_data->last_update_time = GetCurrentTimestamp();

    return SavePlayerData(*player_data);
}

bool CharacterGrowthHandler::ResetAttribute(uint64_t steam_id)
{
    auto player_data = GetPlayerData(steam_id);
    if (!player_data) return false;

    player_data->available_points += player_data->total_attribute_points;
    player_data->strength = 0;
    player_data->agility = 0;
    player_data->intelligence = 0;
    player_data->constitution = 0;
    player_data->total_attribute_points = 0;
    player_data->last_update_time = GetCurrentTimestamp();

    return SavePlayerData(*player_data);
}

std::shared_ptr<PlayerCharacterData> CharacterGrowthHandler::LoadFromDatabase(uint64_t steam_id)
{
    auto db = DatabasePool::Instance().GetConnection();
    if (!db) return nullptr;

    std::ostringstream sql;
    sql << "SELECT steam_id, base_level, season_level, available_points, "
        << "strength, agility, intelligence, constitution, total_attribute_points, last_update_time "
        << "FROM player_character WHERE steam_id = " << steam_id;

    auto player_data = std::make_shared<PlayerCharacterData>();

    if (db->Query(sql.str()) && db->NextRow())
    {
        MYSQL_ROW row = mysql_fetch_row(db->GetResult());
        player_data->steam_id = std::stoull(row[0]);
        player_data->base_level = std::stoul(row[1]);
        player_data->season_level = std::stoul(row[2]);
        player_data->available_points = std::stoul(row[3]);
        player_data->strength = std::stoul(row[4]);
        player_data->agility = std::stoul(row[5]);
        player_data->intelligence = std::stoul(row[6]);
        player_data->constitution = std::stoul(row[7]);
        player_data->total_attribute_points = std::stoul(row[8]);
        player_data->last_update_time = std::stoull(row[9]);

        db->FreeResult();
        DatabasePool::Instance().ReturnConnection(std::move(db));
        return player_data;
    }

    db->FreeResult();
    DatabasePool::Instance().ReturnConnection(std::move(db));
    return nullptr;
}

std::shared_ptr<PlayerCharacterData> CharacterGrowthHandler::LoadFromCache(uint64_t steam_id)
{
    auto cache_key = GetCacheKey(steam_id);
    auto cached = RedisPool::Instance().Get(cache_key);

    if (cached.has_value())
    {
        auto player_data = std::make_shared<PlayerCharacterData>();
        return player_data;
    }

    return nullptr;
}

std::string CharacterGrowthHandler::GetCacheKey(uint64_t steam_id)
{
    return "cache:player_character:" + std::to_string(steam_id);
}

uint64_t CharacterGrowthHandler::GetCurrentTimestamp()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}