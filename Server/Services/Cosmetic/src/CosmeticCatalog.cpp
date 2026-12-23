#include "CosmeticCatalog.h"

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

    if (const char* env_path = std::getenv("ENDLESS_TOWER_COSMETIC_CATALOG"))
    {
        return env_path;
    }

    const std::vector<std::string> candidates = {
        "Config/cosmetic_catalog.json",
        "../Config/cosmetic_catalog.json",
        "../../Config/cosmetic_catalog.json",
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

bool IsValidId(const std::string& value, size_t max_length)
{
    return !value.empty() && value.size() <= max_length;
}
}

CosmeticCatalog::CosmeticCatalog(std::vector<CosmeticCatalogEntryRecord> entries,
                                 uint32_t content_version)
    : entries_(std::move(entries)), content_version_(content_version)
{
}

bool CosmeticCatalog::Find(const std::string& cosmetic_id, CosmeticCatalogEntryRecord* out) const
{
    for (const auto& entry : entries_)
    {
        if (entry.cosmetic_id == cosmetic_id)
        {
            if (out != nullptr)
            {
                *out = entry;
            }
            return true;
        }
    }
    return false;
}

CosmeticCatalog CosmeticCatalog::LoadFromFile(const std::string& explicit_path)
{
    const std::string path = ResolvePath(explicit_path);

    std::ifstream stream(path);
    if (!stream.is_open())
    {
        LOG_WARN("Cosmetic catalog '{}' not found, serving empty catalog", path);
        return {};
    }

    nlohmann::json root;
    try
    {
        stream >> root;
    }
    catch (const std::exception& error)
    {
        LOG_WARN("Cosmetic catalog '{}' parse failed ({}), serving empty catalog", path,
                 error.what());
        return {};
    }

    uint32_t content_version = 0;
    if (root.contains("content_version") && root["content_version"].is_number_unsigned())
    {
        content_version = root["content_version"].get<uint32_t>();
    }

    std::vector<CosmeticCatalogEntryRecord> entries;
    if (root.contains("cosmetics") && root["cosmetics"].is_array())
    {
        for (const auto& item : root["cosmetics"])
        {
            if (!item.is_object() || !item.contains("cosmetic_id") ||
                !item["cosmetic_id"].is_string())
            {
                LOG_WARN("Cosmetic catalog '{}' skips entry without cosmetic_id: {}", path,
                         item.dump());
                continue;
            }

            CosmeticCatalogEntryRecord entry;
            entry.cosmetic_id = item["cosmetic_id"].get<std::string>();
            if (!IsValidId(entry.cosmetic_id, COSMETIC_MAX_ID_LENGTH))
            {
                LOG_WARN("Cosmetic catalog '{}' skips invalid cosmetic_id: {}", path,
                         item.dump());
                continue;
            }

            if (item.contains("itemdefid") && item["itemdefid"].is_number_unsigned())
            {
                entry.itemdefid = item["itemdefid"].get<uint64_t>();
            }
            if (item.contains("name_key") && item["name_key"].is_string())
            {
                entry.name_key = item["name_key"].get<std::string>();
            }
            if (item.contains("set_id") && item["set_id"].is_string())
            {
                entry.set_id = item["set_id"].get<std::string>();
            }
            if (item.contains("rarity") && item["rarity"].is_number_unsigned())
            {
                entry.rarity = item["rarity"].get<uint32_t>();
            }
            if (item.contains("tradable") && item["tradable"].is_boolean())
            {
                entry.tradable = item["tradable"].get<bool>();
            }
            if (item.contains("marketable") && item["marketable"].is_boolean())
            {
                entry.marketable = item["marketable"].get<bool>();
            }
            entry.content_version = content_version;
            entries.push_back(std::move(entry));
        }
    }

    LOG_INFO("Cosmetic catalog loaded from '{}': {} entries, content_version={}", path,
             entries.size(), content_version);
    return CosmeticCatalog(std::move(entries), content_version);
}
