#include "InMemorySkillVariantRepository.h"

bool InMemorySkillVariantRepository::IsUnlocked(uint64_t steam_id, uint32_t skill_id,
                                                uint32_t variant_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return unlocks_.count({steam_id, skill_id, variant_id}) > 0;
}

uint32_t InMemorySkillVariantRepository::CountUnlocked(uint64_t steam_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    uint32_t count = 0;
    for (const auto& key : unlocks_)
    {
        if (std::get<0>(key) == steam_id)
        {
            ++count;
        }
    }
    return count;
}

bool InMemorySkillVariantRepository::Unlock(uint64_t steam_id, uint32_t skill_id,
                                            uint32_t variant_id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    unlocks_.insert({steam_id, skill_id, variant_id});
    return true;
}
