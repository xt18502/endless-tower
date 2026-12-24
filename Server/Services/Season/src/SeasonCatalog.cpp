#include "SeasonCatalog.h"

#include "../../../Common/include/Logger.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>
#include <utility>
#include <vector>

namespace
{
using Json = nlohmann::json;

std::string ResolvePath(const std::string& explicit_path)
{
    if (!explicit_path.empty())
    {
        return explicit_path;
    }

    if (const char* env_path = std::getenv("ENDLESS_TOWER_SEASON_CONFIG"))
    {
        return env_path;
    }

    const std::vector<std::string> candidates = {
        "Config/season_config.json",
        "../Config/season_config.json",
        "../../Config/season_config.json",
    };
    for (const auto& candidate : candidates)
    {
        if (std::filesystem::exists(candidate))
        {
            return candidate;
        }
    }
    return candidates.front();
}

bool ReadUint64(const Json& node, const char* key, uint64_t* out)
{
    if (!node.contains(key))
    {
        return false;
    }
    const Json& value = node[key];
    if (value.is_number_unsigned())
    {
        *out = value.get<uint64_t>();
        return true;
    }
    if (value.is_number_integer())
    {
        const int64_t signed_value = value.get<int64_t>();
        if (signed_value < 0)
        {
            return false;
        }
        *out = static_cast<uint64_t>(signed_value);
        return true;
    }
    return false;
}

bool ReadUint32(const Json& node, const char* key, uint32_t* out)
{
    uint64_t value = 0;
    if (!ReadUint64(node, key, &value) || value > std::numeric_limits<uint32_t>::max())
    {
        return false;
    }
    *out = static_cast<uint32_t>(value);
    return true;
}

std::vector<SeasonTaskDefinition> ParseTasks(const Json& season_node, const std::string& path)
{
    std::vector<SeasonTaskDefinition> tasks;
    if (!season_node.contains("tasks") || !season_node["tasks"].is_array())
    {
        return tasks;
    }

    std::set<uint32_t> seen;
    for (const auto& task_node : season_node["tasks"])
    {
        if (!task_node.is_object())
        {
            LOG_WARN("Season config '{}' skips non-object task: {}", path, task_node.dump());
            continue;
        }

        SeasonTaskDefinition task;
        if (!ReadUint32(task_node, "task_id", &task.task_id) || task.task_id == 0)
        {
            LOG_WARN("Season config '{}' skips task without valid task_id: {}", path,
                     task_node.dump());
            continue;
        }
        if (!seen.insert(task.task_id).second)
        {
            LOG_WARN("Season config '{}' skips duplicate task_id={}", path, task.task_id);
            continue;
        }

        if (task_node.contains("task_name") && task_node["task_name"].is_string())
        {
            task.task_name = task_node["task_name"].get<std::string>();
        }
        if (task.task_name.size() > SEASON_TASK_NAME_MAX_LENGTH)
        {
            LOG_WARN("Season config '{}' skips task_id={} with task_name longer than {}",
                     path, task.task_id, SEASON_TASK_NAME_MAX_LENGTH);
            continue;
        }

        if (!ReadUint32(task_node, "task_type", &task.task_type))
        {
            LOG_WARN("Season config '{}' skips task_id={} without task_type", path, task.task_id);
            continue;
        }
        if (!ReadUint32(task_node, "target_value", &task.target_value))
        {
            LOG_WARN("Season config '{}' skips task_id={} without target_value", path,
                     task.task_id);
            continue;
        }

        tasks.push_back(std::move(task));
    }
    return tasks;
}
}

SeasonCatalog::SeasonCatalog(std::vector<SeasonDefinition> seasons, uint32_t current_season_id,
                             bool placeholder)
    : seasons_(std::move(seasons)),
      current_season_id_(current_season_id),
      placeholder_(placeholder)
{
}

const SeasonDefinition* SeasonCatalog::Find(uint32_t season_id) const
{
    for (const auto& season : seasons_)
    {
        if (season.season_id == season_id)
        {
            return &season;
        }
    }
    return nullptr;
}

const SeasonDefinition* SeasonCatalog::Current() const
{
    return Find(current_season_id_);
}

SeasonCatalog SeasonCatalog::LoadFromFile(const std::string& explicit_path)
{
    const std::string path = ResolvePath(explicit_path);

    std::ifstream stream(path);
    if (!stream.is_open())
    {
        LOG_WARN("Season config '{}' not found, no season is served", path);
        return {};
    }

    Json root;
    try
    {
        stream >> root;
    }
    catch (const std::exception& error)
    {
        LOG_WARN("Season config '{}' parse failed ({}), no season is served", path, error.what());
        return {};
    }

    const bool placeholder =
        root.contains("placeholder") && root["placeholder"].is_boolean() &&
        root["placeholder"].get<bool>();

    uint32_t current_season_id = 0;
    if (!ReadUint32(root, "current_season_id", &current_season_id))
    {
        LOG_WARN("Season config '{}' has no valid current_season_id", path);
        return {};
    }

    std::vector<SeasonDefinition> seasons;
    if (root.contains("seasons") && root["seasons"].is_array())
    {
        std::set<uint32_t> seen;
        for (const auto& season_node : root["seasons"])
        {
            if (!season_node.is_object())
            {
                LOG_WARN("Season config '{}' skips non-object season: {}", path, season_node.dump());
                continue;
            }

            SeasonDefinition season;
            if (!ReadUint32(season_node, "season_id", &season.season_id) || season.season_id == 0)
            {
                LOG_WARN("Season config '{}' skips season without valid season_id: {}", path,
                         season_node.dump());
                continue;
            }
            if (!seen.insert(season.season_id).second)
            {
                LOG_WARN("Season config '{}' skips duplicate season_id={}", path, season.season_id);
                continue;
            }

            if (season_node.contains("season_name") && season_node["season_name"].is_string())
            {
                season.season_name = season_node["season_name"].get<std::string>();
            }
            ReadUint64(season_node, "start_time", &season.start_time);
            ReadUint64(season_node, "end_time", &season.end_time);
            if (season_node.contains("is_active") && season_node["is_active"].is_boolean())
            {
                season.is_active = season_node["is_active"].get<bool>();
            }
            season.tasks = ParseTasks(season_node, path);
            seasons.push_back(std::move(season));
        }
    }

    SeasonCatalog catalog(std::move(seasons), current_season_id, placeholder);
    if (placeholder)
    {
        size_t task_count = 0;
        for (const auto& season : catalog.Seasons())
        {
            task_count += season.tasks.size();
        }
        LOG_WARN("Season config '{}' is PLACEHOLDER content ({} tasks): do not treat it as live data; "
                 "remove \"placeholder\" after the real season content is filled in",
                 path, task_count);
    }

    if (!catalog.HasConfig())
    {
        LOG_WARN("Season config '{}' current_season_id={} is not defined", path, current_season_id);
    }
    else
    {
        const SeasonDefinition* current = catalog.Current();
        LOG_INFO("Season config loaded from '{}': current season_id={}, name='{}', tasks={}", path,
                 current->season_id, current->season_name, current->tasks.size());
    }
    return catalog;
}
