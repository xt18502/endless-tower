#include "ConfigManager.h"
#include "Logger.h"
#include <fstream>

ConfigManager& ConfigManager::Instance()
{
    static ConfigManager instance;
    return instance;
}

bool ConfigManager::Initialize(const std::string& config_path)
{
    config_path_ = config_path;

    try
    {
        std::ifstream file(config_path);
        if (!file.is_open())
        {
            LOG_ERROR("Failed to open config file: {}", config_path);
            return false;
        }

        file >> config_;
        LOG_INFO("Config loaded from: {}", config_path);
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Failed to parse config: {}", e.what());
        return false;
    }
}

void ConfigManager::Reload()
{
    Initialize(config_path_);
}

std::string ConfigManager::GetString(const std::string& section, const std::string& key, const std::string& default_value)
{
    try
    {
        if (config_.contains(section) && config_[section].contains(key))
        {
            return config_[section][key].get<std::string>();
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("Failed to get string: {}/{}, error: {}", section, key, e.what());
    }
    return default_value;
}

int32_t ConfigManager::GetInt32(const std::string& section, const std::string& key, int32_t default_value)
{
    try
    {
        if (config_.contains(section) && config_[section].contains(key))
        {
            return config_[section][key].get<int32_t>();
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("Failed to get int32: {}/{}, error: {}", section, key, e.what());
    }
    return default_value;
}

uint32_t ConfigManager::GetUint32(const std::string& section, const std::string& key, uint32_t default_value)
{
    try
    {
        if (config_.contains(section) && config_[section].contains(key))
        {
            return config_[section][key].get<uint32_t>();
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("Failed to get uint32: {}/{}, error: {}", section, key, e.what());
    }
    return default_value;
}

int64_t ConfigManager::GetInt64(const std::string& section, const std::string& key, int64_t default_value)
{
    try
    {
        if (config_.contains(section) && config_[section].contains(key))
        {
            return config_[section][key].get<int64_t>();
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("Failed to get int64: {}/{}, error: {}", section, key, e.what());
    }
    return default_value;
}

uint64_t ConfigManager::GetUint64(const std::string& section, const std::string& key, uint64_t default_value)
{
    try
    {
        if (config_.contains(section) && config_[section].contains(key))
        {
            return config_[section][key].get<uint64_t>();
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("Failed to get uint64: {}/{}, error: {}", section, key, e.what());
    }
    return default_value;
}

bool ConfigManager::GetBool(const std::string& section, const std::string& key, bool default_value)
{
    try
    {
        if (config_.contains(section) && config_[section].contains(key))
        {
            return config_[section][key].get<bool>();
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("Failed to get bool: {}/{}, error: {}", section, key, e.what());
    }
    return default_value;
}

Json ConfigManager::GetJson(const std::string& section, const std::string& key)
{
    try
    {
        if (config_.contains(section) && config_[section].contains(key))
        {
            return config_[section][key];
        }
    }
    catch (const std::exception& e)
    {
        LOG_WARN("Failed to get json: {}/{}, error: {}", section, key, e.what());
    }
    return Json();
}