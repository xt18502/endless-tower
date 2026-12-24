#include "TowerGateCatalog.h"

#include "Logger.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <utility>
#include <vector>

namespace
{
std::string ResolvePath(const std::string& explicit_path)
{
    if (!explicit_path.empty())
    {
        return explicit_path;
    }

    if (const char* env_path = std::getenv("ENDLESS_TOWER_GATE_CONFIG"))
    {
        return env_path;
    }

    const std::vector<std::string> candidates = {
        "Config/tower_gate_map.json",
        "../Config/tower_gate_map.json",
        "../../Config/tower_gate_map.json",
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
}

TowerGateCatalog::TowerGateCatalog(std::unordered_map<std::string, uint32_t> gate_by_tower)
    : gate_by_tower_(std::move(gate_by_tower))
{
}

bool TowerGateCatalog::FindGateId(const std::string& tower_id, uint32_t* gate_id) const
{
    if (tower_id.empty())
    {
        return false;
    }

    const auto it = gate_by_tower_.find(tower_id);
    if (it == gate_by_tower_.end())
    {
        return false;
    }

    if (gate_id != nullptr)
    {
        *gate_id = it->second;
    }
    return true;
}

bool TowerGateCatalog::Owns(const std::string& tower_id, uint32_t gate_id) const
{
    uint32_t mapped_gate_id = 0;
    return FindGateId(tower_id, &mapped_gate_id) && mapped_gate_id == gate_id;
}

TowerGateCatalog TowerGateCatalog::LoadFromFile(const std::string& explicit_path)
{
    const std::string path = ResolvePath(explicit_path);

    std::ifstream stream(path);
    if (!stream.is_open())
    {
        LOG_WARN("Tower gate map '{}' not found: every tower gate unlock and matchmaking gate check "
                 "is rejected until the config exists", path);
        return {};
    }

    nlohmann::json root;
    try
    {
        stream >> root;
    }
    catch (const std::exception& error)
    {
        LOG_WARN("Tower gate map '{}' parse failed ({}): every tower gate unlock and matchmaking gate "
                 "check is rejected", path, error.what());
        return {};
    }

    if (!root.contains("towers") || !root["towers"].is_array())
    {
        LOG_WARN("Tower gate map '{}' has no 'towers' array: every tower gate unlock and matchmaking "
                 "gate check is rejected", path);
        return {};
    }

    std::unordered_map<std::string, uint32_t> entries;
    for (const auto& item : root["towers"])
    {
        if (!item.is_object() || !item.contains("tower_id") || !item["tower_id"].is_string())
        {
            LOG_WARN("Tower gate map '{}' skips entry without string tower_id: {}", path, item.dump());
            continue;
        }

        const std::string tower_id = item["tower_id"].get<std::string>();
        if (tower_id.empty())
        {
            LOG_WARN("Tower gate map '{}' skips entry with empty tower_id: {}", path, item.dump());
            continue;
        }

        if (!item.contains("gate_id") || !item["gate_id"].is_number_integer() ||
            item["gate_id"].get<int64_t>() <= 0)
        {
            LOG_WARN("Tower gate map '{}' skips tower_id='{}' without a positive gate_id", path,
                     tower_id);
            continue;
        }

        const uint32_t gate_id = item["gate_id"].get<uint32_t>();
        if (!entries.emplace(tower_id, gate_id).second)
        {
            LOG_WARN("Tower gate map '{}' skips duplicate tower_id='{}'", path, tower_id);
        }
    }

    if (entries.empty())
    {
        LOG_WARN("Tower gate map '{}' has no usable tower entry: every tower gate unlock and "
                 "matchmaking gate check is rejected", path);
    }
    else
    {
        LOG_INFO("Tower gate map loaded from '{}': {} towers", path, entries.size());
    }
    return TowerGateCatalog(std::move(entries));
}
