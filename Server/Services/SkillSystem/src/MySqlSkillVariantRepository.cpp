#include "MySqlSkillVariantRepository.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/DatabasePool.h"
#include "../../../Common/include/Logger.h"

#include <memory>
#include <string>

bool MySqlSkillVariantRepository::IsUnlocked(uint64_t steam_id, uint32_t skill_id,
                                             uint32_t variant_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const std::string sql = "SELECT 1 FROM skill_variant_unlock WHERE steam_id = " +
                            std::to_string(steam_id) + " AND skill_id = " +
                            std::to_string(skill_id) + " AND variant_id = " +
                            std::to_string(variant_id) + " LIMIT 1";
    if (!conn->Query(sql))
    {
        return false;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return false;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    const bool unlocked = row != nullptr;
    mysql_free_result(result);
    return unlocked;
}

uint32_t MySqlSkillVariantRepository::CountUnlocked(uint64_t steam_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return 0;
    }

    const std::string sql = "SELECT COUNT(*) FROM skill_variant_unlock WHERE steam_id = " +
                            std::to_string(steam_id);
    if (!conn->Query(sql))
    {
        return 0;
    }
    MYSQL_RES* result = conn->GetResult();
    if (result == nullptr)
    {
        return 0;
    }
    MYSQL_ROW row = mysql_fetch_row(result);
    const uint32_t count = row != nullptr && row[0] != nullptr
                               ? static_cast<uint32_t>(std::stoul(row[0]))
                               : 0;
    mysql_free_result(result);
    return count;
}

bool MySqlSkillVariantRepository::Unlock(uint64_t steam_id, uint32_t skill_id, uint32_t variant_id)
{
    auto conn = DatabasePool::Instance().GetConnection();
    if (!conn)
    {
        return false;
    }

    const uint64_t now = static_cast<uint64_t>(GetCurrentTimestamp());
    const std::string sql =
        "INSERT INTO skill_variant_unlock (steam_id, skill_id, variant_id, unlocked_at) VALUES (" +
        std::to_string(steam_id) + ", " + std::to_string(skill_id) + ", " +
        std::to_string(variant_id) + ", " + std::to_string(now) +
        ") ON DUPLICATE KEY UPDATE unlocked_at = unlocked_at";
    if (!conn->Execute(sql))
    {
        LOG_ERROR("Unlock variant failed: steam_id={}, skill_id={}, variant_id={}, error={}",
                  steam_id, skill_id, variant_id, conn->GetErrorNo());
        return false;
    }
    return true;
}
