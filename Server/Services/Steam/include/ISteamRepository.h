#pragma once

#include "SteamTypes.h"

#include <cstdint>
#include <string>

// 8007 本地持久化抽象：内存实现用于无库降级与单元测试，MySQL 实现见 MySqlSteamRepository。
// 表结构：schema.sql 的 player_achievements / steam_leaderboards / player_cloud_saves
// 与 011 迁移新增的 steam_session。
class ISteamRepository
{
public:
    virtual ~ISteamRepository() = default;

    virtual const char* Name() const = 0;

    // steam_session：同一 (steam_id, token_hash) 只保留一条，重复校验刷新有效期
    virtual bool SaveSession(const SteamSessionRecord& record) = 0;
    virtual bool HasActiveSession(uint64_t steam_id, const std::string& token_hash,
                                  uint64_t now) = 0;

    virtual bool SaveAchievement(uint64_t steam_id, const std::string& achievement_id,
                                 uint64_t unlock_time) = 0;
    virtual bool SaveLeaderboard(uint64_t steam_id, const std::string& leaderboard_name,
                                 int32_t score, uint64_t update_time) = 0;
    virtual bool SaveCloudSave(uint64_t steam_id, const std::string& save_data,
                               uint64_t update_time) = 0;
};
