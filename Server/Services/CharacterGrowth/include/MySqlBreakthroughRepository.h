#pragma once

#include "IBreakthroughRepository.h"

// MySQL 实现：表见 DataLayer/MySQL/migrations/002_v2_contract_increment.sql（player_breakthrough）
class MySqlBreakthroughRepository final : public IBreakthroughRepository
{
public:
    const char* Name() const override { return "MySQL"; }

    BreakthroughRecord Get(uint64_t steam_id) override;
    BreakthroughApplyResult Apply(const BreakthroughApply& request) override;
};
