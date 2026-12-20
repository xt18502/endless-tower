#pragma once

#include <cstdint>
#include <mutex>
#include <string>

// 赛季重置幂等与编排进度（全仓统一实现）。
//
// 口径（与赛季制模块详细设计文档、概要设计 3.11 一致）：
//   - 每一步的幂等键为 season:reset:{season_id}:{step}（Redis Hash，TTL 7 天）；
//     Hash 的 field 是玩家维度（steam_id），因为第 4~8 步是按玩家粒度执行的；
//     第 1/2/3/9 步是赛季维度，field 固定为 kSeasonScope。
//   - 编排进度写 season:reset:{season_id}:progress（JSON），用于失败后续跑：
//     记录 last_completed_step，重跑时从下一步开始，已完成的步骤不再重复执行。
//   - Redis 不可用时退化为进程内表：单实例开发环境仍能保证同一次运行内幂等，
//     但重启会丢失幂等记录（多实例部署必须恢复 Redis），会在日志中告警。
namespace SeasonReset
{
    constexpr uint32_t kStepTtlSeconds = 7 * 24 * 3600;
    constexpr const char* kSeasonScope = "season";

    // 一步的执行守卫：Begin 内部先按 (season, step, 玩家) 加锁，避免并发同键穿透；
    // already_done 为 true 表示幂等命中，调用方应直接回放 result（可能为空）。
    struct StepGuard
    {
        bool already_done = false;
        std::string result;
        std::unique_lock<std::mutex> lock;
    };

    // 开始一步：加锁 + 查询是否已执行。成功执行后必须调用 Finish 落幂等标记；
    // 失败时不要调用 Finish，这样重跑会重新执行该玩家（数据库条件更新本身也是幂等的）。
    StepGuard Begin(uint64_t steam_id, uint32_t season_id, uint32_t step);
    void Finish(uint64_t steam_id, uint32_t season_id, uint32_t step, const std::string& result = std::string());

    // 只读查询：该玩家（steam_id=0 表示赛季维度）的这一步是否已完成
    bool IsDone(uint64_t steam_id, uint32_t season_id, uint32_t step);

    // 赛季维度步骤（1/2/3/9）的简写：steam_id 传 0
    inline StepGuard BeginSeasonStep(uint32_t season_id, uint32_t step)
    {
        return Begin(0, season_id, step);
    }

    std::string StepKey(uint32_t season_id, uint32_t step);
    std::string ProgressKey(uint32_t season_id);

    struct Progress
    {
        uint32_t last_completed_step = 0;
        std::string state;      // running / failed / completed
        uint64_t update_time = 0;
    };

    Progress LoadProgress(uint32_t season_id);
    void SaveProgress(uint32_t season_id, const Progress& progress);
} // namespace SeasonReset
