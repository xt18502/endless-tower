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

Json ConfigManager::GetServiceConfig(const std::string& service_name) const
{
    if (!config_.contains("services") || !config_["services"].is_array())
    {
        return Json();
    }

    for (const auto& service : config_["services"])
    {
        if (service.value("name", std::string()) == service_name)
        {
            return service;
        }
    }
    return Json();
}

uint16_t ConfigManager::GetServicePort(const std::string& service_name, uint16_t default_port) const
{
    Json service = GetServiceConfig(service_name);
    if (!service.is_null() && service.contains("port"))
    {
        return static_cast<uint16_t>(service.value("port", static_cast<int>(default_port)));
    }
    return default_port;
}

std::string ConfigManager::GetServiceHost(const std::string& service_name, const std::string& default_host) const
{
    Json service = GetServiceConfig(service_name);
    if (!service.is_null() && service.contains("host"))
    {
        return service.value("host", default_host);
    }
    return default_host;
}