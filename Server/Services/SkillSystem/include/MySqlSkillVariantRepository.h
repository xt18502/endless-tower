#pragma once

#include "ISkillVariantRepository.h"

// MySQL 实现：表见 DataLayer/MySQL/migrations/002_v2_contract_increment.sql（skill_variant_unlock）
class MySqlSkillVariantRepository final : public ISkillVariantRepository
{
public:
    const char* Name() const override { return "MySQL"; }

    bool IsUnlocked(uint64_t steam_id, uint32_t skill_id, uint32_t variant_id) override;
    uint32_t CountUnlocked(uint64_t steam_id) override;
    bool Unlock(uint64_t steam_id, uint32_t skill_id, uint32_t variant_id) override;
};
