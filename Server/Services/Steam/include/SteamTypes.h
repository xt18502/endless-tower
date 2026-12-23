#pragma once

#include <cstdint>
#include <string>

// 8007 领域模型：与 proto 解耦，供 gateway / repository / 单元测试复用。
// 本地表只是 Steam 平台状态的镜像与审计；平台侧不可用时一律 fail closed。

inline constexpr size_t STEAM_ACHIEVEMENT_ID_MAX_LENGTH = 64;
inline constexpr size_t STEAM_LEADERBOARD_NAME_MAX_LENGTH = 64;
inline constexpr size_t STEAM_SESSION_TOKEN_MAX_LENGTH = 512;
inline constexpr size_t STEAM_SESSION_TOKEN_HASH_LENGTH = 64;  // SHA-256 十六进制
inline constexpr size_t STEAM_MAX_SAVE_DATA_BYTES = 64 * 1024;
inline constexpr uint32_t STEAM_SESSION_TTL_SECONDS = 3600;

// steam_session：本地会话表，token 只保存 SHA-256 摘要
struct SteamSessionRecord
{
    uint64_t steam_id = 0;
    std::string token_hash;
    uint64_t issued_at = 0;
    uint64_t expires_at = 0;
    uint64_t last_seen_at = 0;
    bool revoked = false;
};

// player_achievements：本地成就镜像
struct SteamAchievementRecord
{
    uint64_t steam_id = 0;
    std::string achievement_id;
    uint64_t unlock_time = 0;
};

// steam_leaderboards：本地排行榜镜像
struct SteamLeaderboardRecord
{
    uint64_t steam_id = 0;
    std::string leaderboard_name;
    int32_t score = 0;
    uint64_t update_time = 0;
};

// player_cloud_saves：本地云存档镜像
struct SteamCloudSaveRecord
{
    uint64_t steam_id = 0;
    std::string save_data;
    uint64_t update_time = 0;
};
