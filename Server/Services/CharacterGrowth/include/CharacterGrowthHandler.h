#pragma once

#include "CharacterGrowthServiceImpl.h"
#include "CharacterGrowthHandler.h"
#include "../../../Common/include/CommonDef.h"
#include <cstdint>
#include <mutex>

struct PlayerCharacterData
{
    uint64_t steam_id = 0;
    uint32_t base_level = 1;
    uint32_t season_level = 0;
    uint32_t available_points = 0;
    uint32_t strength = 0;
    uint32_t agility = 0;
    uint32_t intelligence = 0;
    uint32_t constitution = 0;
    uint32_t total_attribute_points = 0;
    uint64_t last_update_time = 0;
};

// 角色成长数据访问层。
//
// 缓存策略：cache-aside（Redis key: cache:player_character:{steam_id}，TTL 2 小时）
//   - 读：先查 Redis，未命中再查 MySQL 并回填；
//   - 写：先写 MySQL，再删除 Redis 键（删除而不是更新，避免并发写把旧值写回缓存）；
//   - Redis 不可用时直接穿透到 MySQL，不影响业务正确性。
// 建档：契约中没有建号接口，首次访问时 EnsurePlayer() 用 INSERT IGNORE 自动建档（1 级、0 点）。
class CharacterGrowthHandler
{
public:
    static CharacterGrowthHandler& Instance();

    bool Initialize();
    void Shutdown();

    // 查缓存/数据库；数据库无记录返回 nullptr
    std::shared_ptr<PlayerCharacterData> GetPlayerData(uint64_t steam_id);
    // 首次访问自动建档，返回 1 级初始角色；数据库不可用返回 nullptr
    std::shared_ptr<PlayerCharacterData> EnsurePlayer(uint64_t steam_id);

    bool SavePlayerData(const PlayerCharacterData& data);

    // 加点：属性点不足返回 false；成功后失效缓存
    bool AllocateAttribute(uint64_t steam_id, const std::string& attribute_type, uint32_t points);
    // 洗点：把已分配点全部退回；天然幂等（第二次调用没有可退回的点）
    bool ResetAttribute(uint64_t steam_id);

private:
    CharacterGrowthHandler() = default;
    ~CharacterGrowthHandler() = default;
    CharacterGrowthHandler(const CharacterGrowthHandler&) = delete;
    CharacterGrowthHandler& operator=(const CharacterGrowthHandler&) = delete;

    std::shared_ptr<PlayerCharacterData> LoadFromDatabase(uint64_t steam_id);
    std::shared_ptr<PlayerCharacterData> LoadFromCache(uint64_t steam_id);
    void InvalidateCache(uint64_t steam_id);
    uint32_t CacheTtlSeconds() const;
    static std::string GetCacheKey(uint64_t steam_id);

    std::mutex init_mutex_;
    bool initialized_ = false;
};
