#pragma once

#include "SkillManager.h"

#include <cstdint>
#include <memory>

// 阶段锁接口：技能解锁依赖塔层/阶段进度（TowerClimbService 尚未实现）。
//
// 这里只定义接口与默认实现，不直接依赖 TowerClimb：
//   - 默认实现只校验技能数据存在，等价于“当前阶段全部解锁”；
//   - 后续接入爬塔进度时，实现一个调用 TowerClimb.GetTowerProgress 的 provider，
//     通过 SetStageLockProvider 注入即可，技能装备/升级的调用方无需改动。
class StageLockProvider
{
public:
    virtual ~StageLockProvider() = default;

    // 该玩家在指定技能上是否已通过阶段锁
    virtual bool IsSkillUnlocked(uint64_t steam_id, const SkillData& skill) = 0;
};

std::shared_ptr<StageLockProvider> GetStageLockProvider();
void SetStageLockProvider(std::shared_ptr<StageLockProvider> provider);
