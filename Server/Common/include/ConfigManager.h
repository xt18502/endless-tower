#pragma once

#include <string>
#include <memory>
#include <nlohmann/json.hpp>

using Json = nlohmann::json;

class ConfigManager
{
public:
    static ConfigManager& Instance();

    bool Initialize(const std::string& config_path);
    void Reload();

    std::string GetString(const std::string& section, const std::string& key, const std::string& default_value = "");
    int32_t GetInt32(const std::string& section, const std::string& key, int32_t default_value = 0);
    uint32_t GetUint32(const std::string& section, const std::string& key, uint32_t default_value = 0);
    int64_t GetInt64(const std::string& section, const std::string& key, int64_t default_value = 0);
    uint64_t GetUint64(const std::string& section, const std::string& key, uint64_t default_value = 0);
    bool GetBool(const std::string& section, const std::string& key, bool default_value = false);
    Json GetJson(const std::string& section, const std::string& key);
    // 整个配置文档，供启动骨架读取 services 数组等顶层结构
    const Json& GetRoot() const { return config_; }

private:
    ConfigManager() = default;
    ~ConfigManager() = default;
    ConfigManager(const ConfigManager&) = delete;
    ConfigManager& operator=(const ConfigManager&) = delete;

    Json config_;
    std::string config_path_;
};