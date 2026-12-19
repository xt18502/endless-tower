#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct SeasonInfo
{
    uint32_t season_id = 0;
    std::string season_name;
    uint64_t start_time = 0;
    uint64_t end_time = 0;
    bool is_active = false;
    uint32_t season_state = 0;   // 0 未开启；1 运行中；2 已结束；3 结算中；4 已重置
};

struct SeasonTask
{
    uint32_t task_id;
    uint32_t season_id;
    std::string task_name;
    uint32_t task_type;
    uint32_t target_value;
    uint32_t progress;
    bool completed;
    uint32_t reward_id;
};

// 赛季元数据管理。
//
// 说明：schema.sql 没有赛季定义表（seasons），赛季元数据只能来自配置 season.*；
// 运行期状态（当前赛季、结算状态）写 Redis，避免为了状态改共享表结构。
class SeasonManager
{
public:
    static SeasonManager& Instance();

    bool Initialize();
    void Shutdown();

    std::shared_ptr<SeasonInfo> GetCurrentSeason();
    bool IsSeasonActive(uint32_t season_id);

    uint32_t GetCurrentSeasonId();
    void SetCurrentSeasonId(uint32_t season_id);
    uint32_t GetSeasonState(uint32_t season_id);
    void SetSeasonState(uint32_t season_id, uint32_t state);

    std::vector<std::shared_ptr<SeasonTask>> GetSeasonTasks(uint64_t steam_id, uint32_t season_id);
    bool UpdateTaskProgress(uint64_t steam_id, uint32_t task_id, uint32_t progress);
    bool CompleteTask(uint64_t steam_id, uint32_t task_id);

    bool ResetSeasonData(uint32_t season_id);

private:
    SeasonManager() = default;
    ~SeasonManager() = default;
    SeasonManager(const SeasonManager&) = delete;
    SeasonManager& operator=(const SeasonManager&) = delete;

    void EnsureLoaded();

    std::shared_ptr<SeasonInfo> current_season_;
    bool loaded_ = false;
};
