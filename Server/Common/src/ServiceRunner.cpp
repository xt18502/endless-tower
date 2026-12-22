#include "ServiceRunner.h"
#include "ConfigManager.h"
#include "DatabasePool.h"
#include "Logger.h"
#include "RedisPool.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>

namespace
{
volatile std::sig_atomic_t g_shutdown_requested = 0;

void HandleSignal(int /*sig*/)
{
    g_shutdown_requested = 1;
}

// 支持 ${ENV_NAME} 形式从环境变量读取敏感配置，避免把密码写进配置文件或代码
std::string ExpandEnv(const std::string& value)
{
    if (value.size() > 3 && value.rfind("${", 0) == 0 && value.back() == '}')
    {
        std::string env_name = value.substr(2, value.size() - 3);
        const char* env_value = std::getenv(env_name.c_str());
        return env_value ? std::string(env_value) : std::string();
    }
    return value;
}

std::string ResolveConfigPath(const std::string& explicit_path)
{
    if (!explicit_path.empty())
    {
        return explicit_path;
    }

    if (const char* env_path = std::getenv("ENDLESS_TOWER_CONFIG"))
    {
        return env_path;
    }

    const std::vector<std::string> candidates = {
        "Config/service_config.json",
        "../Config/service_config.json",
        "../../Config/service_config.json",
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

ServiceRunner::ServiceRunner(std::string service_name, std::string config_path)
    : service_name_(std::move(service_name)), config_path_(ResolveConfigPath(config_path))
{
}

ServiceRunner::~ServiceRunner()
{
    if (server_)
    {
        server_->Shutdown();
        server_.reset();
    }
}

bool ServiceRunner::Initialize()
{
    if (!ConfigManager::Instance().Initialize(config_path_))
    {
        std::cerr << "[" << service_name_ << "] failed to load config: " << config_path_ << std::endl;
        return false;
    }

    InitializeLogger();

    if (!LoadServiceConfig())
    {
        LOG_ERROR("Service '{}' is not declared in {}", service_name_, config_path_);
        std::cerr << "[" << service_name_ << "] not found in " << config_path_ << std::endl;
        return false;
    }

    InitializeDataLayer();

    initialized_ = true;
    return true;
}

void ServiceRunner::InitializeLogger()
{
    std::string log_dir = "logs";
    const Json& root = ConfigManager::Instance().GetRoot();
    if (root.contains("logging") && root["logging"].contains("dir"))
    {
        log_dir = root["logging"]["dir"].get<std::string>();
    }

    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    if (ec)
    {
        std::cerr << "[" << service_name_ << "] cannot create log dir " << log_dir
                  << ": " << ec.message() << std::endl;
    }

    Logger::Instance().Initialize(service_name_, log_dir);
}

bool ServiceRunner::LoadServiceConfig()
{
    const Json& root = ConfigManager::Instance().GetRoot();
    if (!root.contains("services") || !root["services"].is_array())
    {
        return false;
    }

    for (const auto& entry : root["services"])
    {
        if (!entry.contains("name") || entry["name"].get<std::string>() != service_name_)
        {
            continue;
        }

        config_.name = service_name_;
        config_.host = entry.value("host", std::string("127.0.0.1"));
        config_.port = static_cast<uint16_t>(entry.value("port", 0));
        config_.grpc_services.clear();

        if (entry.contains("grpc_services") && entry["grpc_services"].is_array())
        {
            for (const auto& service : entry["grpc_services"])
            {
                config_.grpc_services.push_back(service.get<std::string>());
            }
        }

        if (config_.port == 0)
        {
            LOG_ERROR("Service '{}' has invalid port in config", service_name_);
            return false;
        }
        return true;
    }

    return false;
}

void ServiceRunner::InitializeDataLayer()
{
    const Json& root = ConfigManager::Instance().GetRoot();
    if (!root.contains("database"))
    {
        return;
    }

    const Json& database = root["database"];

    if (database.contains("mysql"))
    {
        const Json& mysql = database["mysql"];
        const bool connected = DatabasePool::Instance().Initialize(
            ExpandEnv(mysql.value("host", std::string("127.0.0.1"))),
            static_cast<uint16_t>(mysql.value("port", 3306)),
            ExpandEnv(mysql.value("username", std::string("root"))),
            ExpandEnv(mysql.value("password", std::string())),
            ExpandEnv(mysql.value("database", std::string("endless_tower"))),
            mysql.value("pool_size", 4u));

        if (!connected)
        {
            LOG_WARN("MySQL is not reachable, '{}' starts without database", service_name_);
        }
    }

    if (database.contains("redis"))
    {
        const Json& redis = database["redis"];
        const bool connected = RedisPool::Instance().Initialize(
            ExpandEnv(redis.value("host", std::string("127.0.0.1"))),
            static_cast<uint16_t>(redis.value("port", 6379)),
            ExpandEnv(redis.value("password", std::string())),
            redis.value("db", 0),
            redis.value("pool_size", 4u));

        if (!connected)
        {
            LOG_WARN("Redis is not reachable, '{}' starts without cache", service_name_);
        }
    }
}

void ServiceRunner::RegisterService(grpc::Service* service)
{
    if (service)
    {
        services_.push_back(service);
    }
}

std::string ServiceRunner::InternalToken() const
{
    const Json& root = ConfigManager::Instance().GetRoot();
    if (!root.contains("security") || !root["security"].contains("internal_token"))
    {
        return {};
    }
    return ExpandEnv(root["security"]["internal_token"].get<std::string>());
}

int ServiceRunner::Run()
{
    if (!initialized_)
    {
        return 1;
    }

    const std::string address = config_.host + ":" + std::to_string(config_.port);

    grpc::ServerBuilder builder;
    builder.AddListeningPort(address, grpc::InsecureServerCredentials());
    builder.SetMaxReceiveMessageSize(4 * 1024 * 1024);

    for (auto* service : services_)
    {
        builder.RegisterService(service);
    }

    server_ = builder.BuildAndStart();
    if (!server_)
    {
        LOG_ERROR("{} failed to listen on {}", config_.name, address);
        std::cerr << "[" << config_.name << "] failed to listen on " << address << std::endl;
        return 1;
    }

    std::string grpc_service_names;
    for (const auto& name : config_.grpc_services)
    {
        grpc_service_names += (grpc_service_names.empty() ? "" : ",") + name;
    }
    LOG_INFO("{} listening on {} (grpc services: {})", config_.name, address, grpc_service_names);
    std::cout << "[" << config_.port << "] " << config_.name << " listening on " << address
              << " (grpc services: " << grpc_service_names << ")" << std::endl;

    std::signal(SIGTERM, HandleSignal);
    std::signal(SIGINT, HandleSignal);

    std::atomic<bool> running{true};
    std::thread monitor([this, &running]() {
        while (running.load() && !g_shutdown_requested)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        if (g_shutdown_requested)
        {
            LOG_INFO("shutdown signal received, stopping {}", config_.name);
            server_->Shutdown(std::chrono::system_clock::now() + std::chrono::seconds(3));
        }
    });

    server_->Wait();

    running.store(false);
    if (monitor.joinable())
    {
        monitor.join();
    }

    server_->Shutdown();
    server_.reset();
    services_.clear();

    RedisPool::Instance().Shutdown();
    DatabasePool::Instance().Shutdown();

    LOG_INFO("{} stopped", config_.name);
    std::cout << "[" << config_.port << "] " << config_.name << " stopped" << std::endl;

    Logger::Instance().Shutdown();
    return 0;
}
