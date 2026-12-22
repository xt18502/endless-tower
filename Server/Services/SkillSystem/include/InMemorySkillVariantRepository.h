#pragma once

#include "ISkillVariantRepository.h"

#include <mutex>
#include <set>
#include <tuple>

class InMemorySkillVariantRepository final : public ISkillVariantRepository
{
public:
    const char* Name() const override { return "InMemory"; }

    bool IsUnlocked(uint64_t steam_id, uint32_t skill_id, uint32_t variant_id) override;
    uint32_t CountUnlocked(uint64_t steam_id) override;
    bool Unlock(uint64_t steam_id, uint32_t skill_id, uint32_t variant_id) override;

private:
    std::mutex mutex_;
    std::set<std::tuple<uint64_t, uint32_t, uint32_t>> unlocks_;
};
