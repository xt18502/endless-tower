#pragma once

#include <cstdint>

// 变体解锁持久化：内存实现用于测试/无 MySQL 降级，MySQL 实现见 MySqlSkillVariantRepository。
class ISkillVariantRepository
{
public:
    virtual ~ISkillVariantRepository() = default;

    virtual const char* Name() const = 0;

    virtual bool IsUnlocked(uint64_t steam_id, uint32_t skill_id, uint32_t variant_id) = 0;
    virtual uint32_t CountUnlocked(uint64_t steam_id) = 0;

    // 幂等：已解锁时直接返回 true，不重复扣材料
    virtual bool Unlock(uint64_t steam_id, uint32_t skill_id, uint32_t variant_id) = 0;
};
