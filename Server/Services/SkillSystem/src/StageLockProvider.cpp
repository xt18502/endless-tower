#include "StageLockProvider.h"

#include "Logger.h"

#include <mutex>

namespace
{
    // 默认实现：TowerClimb 未实现前不做塔层校验，技能数据存在即视为解锁。
    // 塔层进度接入后替换成真实 provider，不改调用方。
    class PermissiveStageLockProvider final : public StageLockProvider
    {
    public:
        bool IsSkillUnlocked(uint64_t steam_id, const SkillData& skill) override
        {
            (void)steam_id;
            return skill.skill_id != 0;
        }
    };

    std::mutex g_provider_mutex;
    std::shared_ptr<StageLockProvider> g_provider = std::make_shared<PermissiveStageLockProvider>();
} // namespace

std::shared_ptr<StageLockProvider> GetStageLockProvider()
{
    std::lock_guard<std::mutex> lock(g_provider_mutex);
    return g_provider;
}

void SetStageLockProvider(std::shared_ptr<StageLockProvider> provider)
{
    if (!provider)
    {
        LOG_WARN("SetStageLockProvider 收到空实现，保持当前 provider");
        return;
    }
    std::lock_guard<std::mutex> lock(g_provider_mutex);
    g_provider = std::move(provider);
    LOG_INFO("阶段锁 provider 已替换");
}
