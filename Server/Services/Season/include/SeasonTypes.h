#pragma once

#include <cstdint>
#include <string>
#include <vector>

// 8005 领域模型：与 proto 解耦，供 catalog / repository / 单元测试复用。
// 赛季定义（周期、任务、名称）只来自 Config/season_config.json，不在代码里写死。

inline constexpr uint32_t SEASON_LEADERBOARD_DEFAULT_LIMIT = 100;
inline constexpr size_t SEASON_TASK_NAME_MAX_LENGTH = 255;
inline constexpr size_t SEASON_PLAYER_NAME_MAX_LENGTH = 128;

struct SeasonTaskDefinition
{
    uint32_t task_id = 0;
    std::string task_name;
    uint32_t task_type = 0;
    uint32_t target_value = 0;
};

struct SeasonDefinition
{
    uint32_t season_id = 0;
    std::string season_name;
    uint64_t start_time = 0;  // Unix 秒；0 表示不设下限
    uint64_t end_time = 0;    // Unix 秒；0 表示不设上限
    bool is_active = false;   // 配置总开关，与时间窗口共同决定是否可完成任务

    std::vector<SeasonTaskDefinition> tasks;

    // 当前是否处于可完成任务的状态：配置开关打开且落在 [start_time, end_time] 内
    bool IsRunning(uint64_t now) const;
    const SeasonTaskDefinition* FindTask(uint32_t task_id) const;
};

inline bool SeasonDefinition::IsRunning(uint64_t now) const
{
    if (!is_active)
    {
        return false;
    }
    if (start_time != 0 && now < start_time)
    {
        return false;
    }
    if (end_time != 0 && now > end_time)
    {
        return false;
    }
    return true;
}

inline const SeasonTaskDefinition* SeasonDefinition::FindTask(uint32_t task_id) const
{
    for (const auto& task : tasks)
    {
        if (task.task_id == task_id)
        {
            return &task;
        }
    }
    return nullptr;
}

// season_tasks 中属于某个玩家的进度行（任务定义仍以配置为准）
struct SeasonTaskProgressRecord
{
    uint32_t task_id = 0;
    uint32_t progress = 0;
    bool completed = false;
};

// season_leaderboard 的一行；ranked_seed 只参与排序，不对外输出
struct SeasonLeaderboardRecord
{
    uint32_t season_id = 0;
    uint64_t steam_id = 0;
    std::string player_name;
    uint32_t floor_reached = 0;
    uint32_t score = 0;
    uint64_t ranked_seed = 0;
    uint64_t update_time = 0;
};
