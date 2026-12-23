#pragma once

#include "ISeasonRepository.h"

#include <map>
#include <tuple>
#include <vector>

// 无 MySQL 时的降级实现：任务领取与榜单读取都在进程内存中完成。
// 进程退出后数据不保留，启动日志会明确提示。
class InMemorySeasonRepository final : public ISeasonRepository
{
public:
    const char* Name() const override { return "memory"; }

    bool LoadTaskProgress(uint64_t steam_id, uint32_t season_id,
                          std::vector<SeasonTaskProgressRecord>* out) override;
    bool ClaimTask(uint64_t steam_id, uint32_t season_id, const SeasonTaskDefinition& task,
                   uint64_t now) override;
    bool LoadLeaderboard(uint32_t season_id, uint32_t limit,
                         std::vector<SeasonLeaderboardRecord>* out) override;

    // 仅供测试/对账注入榜单行；生产代码没有写榜路径。
    void SeedLeaderboardEntry(const SeasonLeaderboardRecord& entry);

private:
    using TaskKey = std::tuple<uint64_t, uint32_t, uint32_t>;  // steam_id, season_id, task_id
    std::map<TaskKey, SeasonTaskProgressRecord> tasks_;
    std::vector<SeasonLeaderboardRecord> leaderboard_;
};
