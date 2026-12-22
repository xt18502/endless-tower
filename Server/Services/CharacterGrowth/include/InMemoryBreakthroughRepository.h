#pragma once

#include "IBreakthroughRepository.h"

#include <mutex>
#include <unordered_map>

class InMemoryBreakthroughRepository final : public IBreakthroughRepository
{
public:
    const char* Name() const override { return "InMemory"; }

    BreakthroughRecord Get(uint64_t steam_id) override;
    BreakthroughApplyResult Apply(const BreakthroughApply& request) override;

private:
    std::mutex mutex_;
    std::unordered_map<uint64_t, BreakthroughRecord> records_;
};
