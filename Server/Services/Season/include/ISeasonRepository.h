#pragma once

#include "SeasonTypes.h"

#include <cstdint>
#include <vector>

// 8005 持久化抽象：内存实现用于无库降级与单元测试，MySQL 实现见 MySqlSeasonRepository
// （表结构见 DataLayer/MySQL/migrations/010_season_service.sql）。
// 榜单只读：本接口不提供写榜方法，榜单数据由 8005 之外的写入方落表后仅供查询。
class ISeasonRepository
{
public:
    virtual ~ISeasonRepository() = default;

    virtual const char* Name() const = 0;

    // 玩家在指定赛季的任务进度；没有行时返回空列表且 result=true
    virtual bool LoadTaskProgress(uint64_t steam_id, uint32_t season_id,
                                  std::vector<SeasonTaskProgressRecord>* out) = 0;

    // 领取任务：按 (steam_id, season_id, task_id) 幂等。
    // 首次写入 completed=1；已完成的重复请求保留首次进度与完成状态。
    virtual bool ClaimTask(uint64_t steam_id, uint32_t season_id,
                           const SeasonTaskDefinition& task, uint64_t now) = 0;

    // 榜单按 floor_reached DESC, ranked_seed ASC, steam_id ASC 排序后取前 limit 条
    virtual bool LoadLeaderboard(uint32_t season_id, uint32_t limit,
                                 std::vector<SeasonLeaderboardRecord>* out) = 0;
};
