#pragma once

#include <string>
#include <cstdint>

constexpr const char* SERVICE_NAME = "EndlessTowerServer";
constexpr uint16_t SERVICE_VERSION = 100;

namespace ErrorCode
{
    constexpr int32_t SUCCESS = 0;
    constexpr int32_t FAILED = -1;
    constexpr int32_t INVALID_PARAMETER = -2;
    constexpr int32_t DATABASE_ERROR = -3;
    constexpr int32_t REDIS_ERROR = -4;
    constexpr int32_t RPC_ERROR = -5;
    constexpr int32_t UNAUTHORIZED = -6;
    constexpr int32_t SERVICE_UNAVAILABLE = -7;
    constexpr int32_t INVALID_REQUEST = -8;
    constexpr int32_t RESOURCE_NOT_FOUND = -9;
    constexpr int32_t INSUFFICIENT_PERMISSIONS = -10;
}

namespace ServicePort
{
    constexpr uint16_t CHARACTER_GROWTH = 8001;
    constexpr uint16_t SKILL_SYSTEM = 8002;
    constexpr uint16_t TOWER_CLIMB = 8003;
    constexpr uint16_t SKILL_RESONANCE = 8004;
    constexpr uint16_t SEASON = 8005;
    constexpr uint16_t TRADING = 8006;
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