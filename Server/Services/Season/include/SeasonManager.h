#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct SeasonInfo
{
    uint32_t season_id;
    std::string season_name;
    uint64_t start_time;
    uint64_t end_time;
    bool is_active;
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

class SeasonManager
{
public:
    static SeasonManager& Instance();

    bool Initialize();
    void Shutdown();

    std::shared_ptr<SeasonInfo> GetCurrentSeason();
    bool IsSeasonActive(uint32_t season_id);

    std::vector<std::shared_ptr<SeasonTask>> GetSeasonTasks(uint64_t steam_id, uint32_t season_id);
    bool UpdateTaskProgress(uint64_t steam_id, uint32_t task_id, uint32_t progress);
    bool CompleteTask(uint64_t steam_id, uint32_t task_id);

    bool ResetSeasonData(uint32_t season_id);

private:
    SeasonManager() = default;
    ~SeasonManager() = default;
    SeasonManager(const SeasonManager&) = delete;
    SeasonManager& operator=(const SeasonManager&) = delete;

    std::shared_ptr<SeasonInfo> current_season_;
    uint64_t GetCurrentTimestamp();
};