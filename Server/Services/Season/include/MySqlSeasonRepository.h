#pragma once

#include "ISeasonRepository.h"

// MySQL 实现：任务进度落 schema.sql 已有的 season_tasks，
// 榜单读 010 迁移新增的 season_leaderboard（只读）。
class MySqlSeasonRepository final : public ISeasonRepository
{
public:
    const char* Name() const override { return "mysql"; }

    bool LoadTaskProgress(uint64_t steam_id, uint32_t season_id,
                          std::vector<SeasonTaskProgressRecord>* out) override;
    bool ClaimTask(uint64_t steam_id, uint32_t season_id, const SeasonTaskDefinition& task,
                   uint64_t now) override;
    bool LoadLeaderboard(uint32_t season_id, uint32_t limit,
                         std::vector<SeasonLeaderboardRecord>* out) override;
};
