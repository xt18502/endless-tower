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

    // V2 资产/世界契约错误码（-100 起，按领域分段，避免与旧码冲突）。
    constexpr int32_t INVENTORY_FULL = -100;
    constexpr int32_t ITEM_NOT_FOUND = -101;
    constexpr int32_t INSUFFICIENT_QUANTITY = -102;
    constexpr int32_t ITEM_NOT_TRADABLE = -103;
    constexpr int32_t INVALID_ITEM_LOCATION = -104;
    constexpr int32_t EQUIP_SLOT_MISMATCH = -105;
    constexpr int32_t CURRENCY_INSUFFICIENT = -106;
    constexpr int32_t RECIPE_NOT_FOUND = -107;
    constexpr int32_t MATERIAL_INSUFFICIENT = -108;
    constexpr int32_t DROP_TABLE_NOT_FOUND = -109;
    constexpr int32_t OPERATION_CONFLICT = -110;
    constexpr int32_t TOWER_NOT_UNLOCKED = -111;
    constexpr int32_t TOWER_INSTANCE_NOT_FOUND = -112;
    constexpr int32_t TOWER_INSTANCE_STATE_INVALID = -113;
    constexpr int32_t STONE_SLOT_OCCUPIED = -114;
    constexpr int32_t STONE_TYPE_MISMATCH = -115;
    constexpr int32_t TALENT_POINT_INSUFFICIENT = -116;
    constexpr int32_t TALENT_PREREQUISITE_MISSING = -117;
    constexpr int32_t VERSION_CONFLICT = -118;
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

// V2 目标拓扑：进程总数仍为 8，端口仍在 8001-8008。
// 与旧命名空间的差异：
//   * SkillResonanceService 并入 SkillSystemService 进程（8002）；
//   * 8004 由新增的 ItemService 使用；
//   * 8003 的 TowerClimbService 二进制同时承载 WorldTowerService。
// 切换前请继续使用旧 ServicePort 命名空间。
namespace ServicePortV2
{
    constexpr uint16_t CHARACTER_GROWTH = 8001;
    constexpr uint16_t SKILL_SYSTEM = 8002;      // 同时注册 SkillSystemService + SkillResonanceService
    constexpr uint16_t WORLD_TOWER = 8003;       // 二进制名仍为 TowerClimbService
    constexpr uint16_t ITEM = 8004;              // 新增 ItemService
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