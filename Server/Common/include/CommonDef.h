#pragma once

#include <string>
#include <cstdint>
#include <chrono>

constexpr const char* SERVICE_NAME = "EndlessTowerServer";
constexpr uint16_t SERVICE_VERSION = 100;

namespace ServicePort
{
    constexpr uint16_t CHARACTER_GROWTH = 8001;
    constexpr uint16_t SKILL_SYSTEM = 8002;
    constexpr uint16_t TOWER_CLIMB = 8003;
    // V2：8004 由 SkillResonanceService 改为 ItemService；共鸣 RPC 待 skill_system.proto 扩展回归
    constexpr uint16_t ITEM = 8004;
    constexpr uint16_t SEASON = 8005;
    // V2：8006 由 TradingService 改为 CosmeticService（Steam 外观库存与市场，不做玩家交易）
    constexpr uint16_t COSMETIC = 8006;
    constexpr uint16_t STEAM = 8007;
    constexpr uint16_t ANTI_CHEAT = 8008;
}

#pragma pack(push, 1)
struct PlayerSession
{
    uint64_t steam_id;
    uint64_t session_id;
    uint32_t server_id;
    uint64_t login_time;
};
#pragma pack(pop)

// 秒级 Unix 时间戳，供各服务的持久化逻辑复用
inline uint64_t GetCurrentTimestamp()
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}