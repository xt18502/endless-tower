#include "VariantCatalog.h"

#include "VariantTypes.h"
#include "../../../Common/include/Logger.h"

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

    if (const char* env_path = std::getenv("ENDLESS_TOWER_VARIANT_CONFIG"))
    {
        return env_path;
    }

    const std::vector<std::string> candidates = {
        "Config/skill_variants.json",
        "../Config/skill_variants.json",
        "../../Config/skill_variants.json",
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

VariantCatalog::VariantCatalog(std::unordered_map<uint32_t, uint32_t> season_by_variant,
                               bool placeholder)
    : season_by_variant_(std::move(season_by_variant)), placeholder_(placeholder)
{
}

bool VariantCatalog::IsSeasonVariant(uint32_t variant_id) const
{
    const auto it = season_by_variant_.find(variant_id);
    if (it != season_by_variant_.end())
    {
        return it->second != 0;
    }
    // 配置未收录该变体：按号段兜底
    return ::IsSeasonVariant(variant_id);
}

VariantCatalog VariantCatalog::LoadFromFile(const std::string& explicit_path)
{
    const std::string path = ResolvePath(explicit_path);

    std::ifstream stream(path);
    if (!stream.is_open())
    {
        LOG_WARN("Variant config '{}' not found, fallback to variant_id >= {}", path,
                 VARIANT_SEASON_ID_BASE);
        return {};
    }

    nlohmann::json root;
    try
    {
        stream >> root;
    }
    catch (const std::exception& error)
    {
        LOG_WARN("Variant config '{}' parse failed ({}), fallback to variant_id >= {}", path,
                 error.what(), VARIANT_SEASON_ID_BASE);
        return {};
    }

    const bool placeholder =
        root.contains("placeholder") && root["placeholder"].is_boolean() &&
        root["placeholder"].get<bool>();

    std::unordered_map<uint32_t, uint32_t> entries;
    if (root.contains("variants") && root["variants"].is_array())
    {
        for (const auto& item : root["variants"])
        {
            if (!item.contains("variant_id") || !item["variant_id"].is_number_integer() ||
                item["variant_id"].get<int64_t>() <= 0)
            {
                LOG_WARN("Variant config '{}' skips invalid entry: {}", path, item.dump());
                continue;
            }
            const uint32_t variant_id = item["variant_id"].get<uint32_t>();

            // season_id 为 null 或省略表示常驻变体
            uint32_t season_id = 0;
            if (item.contains("season_id") && !item["season_id"].is_null())
            {
                if (!item["season_id"].is_number_integer() || item["season_id"].get<int64_t>() < 0)
                {
                    LOG_WARN("Variant config '{}' skips invalid season_id: {}", path, item.dump());
                    continue;
                }
                season_id = item["season_id"].get<uint32_t>();
            }
            entries[variant_id] = season_id;
        }
    }

    if (placeholder)
    {
        LOG_WARN("Variant config '{}' is PLACEHOLDER content ({} variants): do not treat it as live "
                 "data; remove \"placeholder\" after the real variants are filled in",
                 path, entries.size());
    }
    else
    {
        LOG_INFO("Variant catalog loaded from '{}': {} entries", path, entries.size());
    }
    return VariantCatalog(std::move(entries), placeholder);
}
