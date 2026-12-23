#include "InMemorySeasonRepository.h"

#include <algorithm>
#include <utility>

bool InMemorySeasonRepository::LoadTaskProgress(uint64_t steam_id, uint32_t season_id,
                                                std::vector<SeasonTaskProgressRecord>* out)
{
    if (out == nullptr)
    {
        return false;
    }
    out->clear();
    for (const auto& pair : tasks_)
    {
        if (std::get<0>(pair.first) == steam_id && std::get<1>(pair.first) == season_id)
        {
            out->push_back(pair.second);
        }
    }
    return true;
}

bool InMemorySeasonRepository::ClaimTask(uint64_t steam_id, uint32_t season_id,
                                         const SeasonTaskDefinition& task, uint64_t now)
{
    (void)now;
    const TaskKey key{steam_id, season_id, task.task_id};
    auto it = tasks_.find(key);
    if (it == tasks_.end())
    {
        SeasonTaskProgressRecord record;
        record.task_id = task.task_id;
        record.progress = task.target_value;
        record.completed = true;
        tasks_.emplace(key, record);
        return true;
    }

    // 已完成的重复领取保留首次结果，不重复累加
    if (!it->second.completed)
    {
        it->second.completed = true;
        it->second.progress = std::max(it->second.progress, task.target_value);
    }
    return true;
}

bool InMemorySeasonRepository::LoadLeaderboard(uint32_t season_id, uint32_t limit,
                                               std::vector<SeasonLeaderboardRecord>* out)
{
    if (out == nullptr)
    {
        return false;
    }
    out->clear();
    for (const auto& entry : leaderboard_)
    {
        if (entry.season_id == season_id)
        {
            out->push_back(entry);
        }
    }

    std::sort(out->begin(), out->end(),
              [](const SeasonLeaderboardRecord& lhs, const SeasonLeaderboardRecord& rhs) {
                  if (lhs.floor_reached != rhs.floor_reached)
                  {
                      return lhs.floor_reached > rhs.floor_reached;
                  }
                  if (lhs.ranked_seed != rhs.ranked_seed)
                  {
                      return lhs.ranked_seed < rhs.ranked_seed;
                  }
                  return lhs.steam_id < rhs.steam_id;
              });

    if (limit != 0 && out->size() > limit)
    {
        out->resize(limit);
    }
    return true;
}

void InMemorySeasonRepository::SeedLeaderboardEntry(const SeasonLeaderboardRecord& entry)
{
    leaderboard_.push_back(entry);
}
