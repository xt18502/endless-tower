#pragma once

#include "CharacterGrowthServiceImpl.h"
#include "../../../Common/include/CommonDef.h"
#include <memory>
#include <unordered_map>
#include <mutex>

struct PlayerCharacterData
{
    uint64_t steam_id;
    uint32_t base_level;
    uint32_t season_level;
    uint32_t available_points;
    uint32_t strength;
    uint32_t agility;
    uint32_t intelligence;
    uint32_t constitution;
    uint32_t total_attribute_points;
    uint64_t last_update_time;
};

class CharacterGrowthHandler
{
public:
    static CharacterGrowthHandler& Instance();

    bool Initialize();
    void Shutdown();

    std::shared_ptr<PlayerCharacterData> GetPlayerData(uint64_t steam_id);
    bool SavePlayerData(const PlayerCharacterData& data);
    bool UpdateLevel(uint64_t steam_id, uint32_t new_level);
    bool AllocateAttribute(uint64_t steam_id, const std::string& attribute_type, uint32_t points);
    bool ResetAttribute(uint64_t steam_id);

private:
    CharacterGrowthHandler() = default;
    ~CharacterGrowthHandler() = default;
    CharacterGrowthHandler(const CharacterGrowthHandler&) = delete;
    CharacterGrowthHandler& operator=(const CharacterGrowthHandler&) = delete;

    std::shared_ptr<PlayerCharacterData> LoadFromDatabase(uint64_t steam_id);
    std::shared_ptr<PlayerCharacterData> LoadFromCache(uint64_t steam_id);
    std::string GetCacheKey(uint64_t steam_id);
    uint64_t GetCurrentTimestamp();

    std::unordered_map<uint64_t, std::shared_ptr<PlayerCharacterData>> player_data_cache_;
    std::mutex cache_mutex_;
};