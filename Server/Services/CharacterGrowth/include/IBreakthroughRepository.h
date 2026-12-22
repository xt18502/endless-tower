#pragma once

#include "BreakthroughTypes.h"

// 突破进度持久化：内存实现用于测试/无 MySQL 降级，MySQL 实现见 MySqlBreakthroughRepository。
class IBreakthroughRepository
{
public:
    virtual ~IBreakthroughRepository() = default;

    virtual const char* Name() const = 0;

    // 无记录时返回 count=0 的空记录
    virtual BreakthroughRecord Get(uint64_t steam_id) = 0;

    // 幂等：同一 idempotency_key 重放返回首次结果；expected_count 不匹配视为并发冲突
    virtual BreakthroughApplyResult Apply(const BreakthroughApply& request) = 0;
};
