#include "ServiceRunner.h"
#include "Logger.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>

namespace
{
#ifdef _WIN32
std::unique_ptr<grpc::Server> g_server;

void HandleSignal(int)
{
    if (g_server)
    {
        g_server->Shutdown(std::chrono::system_clock::now() + std::chrono::seconds(5));
    }
}
#endif

std::string FindConfigPath()
{
    if (const char* env = std::getenv("ET_CONFIG_PATH"))
    {
        return env;
    }

    const char* candidates[] = {
        "Config/service_config.json",
        "../Config/service_config.json",
        "../../Config/service_config.json"
    };

    for (const char* candidate : candidates)
    {
        if (std::filesystem::exists(candidate))
        {
            return candidate;
        }
    }

    return candidates[0];
}

struct ServiceSettings
{
    std::string host = "0.0.0.0";
    uint16_t port = 0;
    std::string log_dir = "logs";
};

ServiceSettings LoadSettings(const std::string& service_name, uint16_t default_port)
{
    ServiceSettings settings;
    settings.port = default_port;

    const std::string config_path = FindConfigPath();
    std::ifstream file(config_path);
    if (!file.is_open())
    {
        std::cerr << "Config file not found: " << config_path << ", using defaults" << std::endl;
        return settings;
    }

    try
    {
        nlohmann::json config;
        file >> config;

        if (config.contains("services") && config["services"].is_array())
        {
            for (const auto& entry : config["services"])
            {
                if (entry.value("name", "") != service_name)
                {
                    continue;
                }
                settings.host = entry.value("host", settings.host);
                settings.port = static_cast<uint16_t>(entry.value("port", static_cast<int>(default_port)));
                break;
            }
        }

        if (config.contains("logging") && config["logging"].contains("path"))
        {
            settings.log_dir = config["logging"]["path"].get<std::string>();
        }
    }
    catch (const std::exception& e)
    {
        std::cerr << "Failed to parse " << config_path << ": " << e.what() << ", using defaults" << std::endl;
    }

    return settings;
}
} // namespace

int RunService(const std::string& service_name, uint16_t default_port, grpc::Service* service)
{
    const ServiceSettings settings = LoadSettings(service_name, default_port);

    std::error_code ec;
    std::filesystem::create_directories(settings.log_dir, ec);

    Logger::Instance().Initialize(service_name, settings.log_dir);

    const std::string address = settings.host + ":" + std::to_string(settings.port);

#ifndef _WIN32
    // Block SIGINT/SIGTERM before gRPC spawns its threads, so every thread
    // inherits the mask and signals are delivered to sigwait below.
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
#endif

    grpc::ServerBuilder builder;
    builder.AddListeningPort(address, grpc::InsecureServerCredentials());
    builder.RegisterService(service);
    std::unique_ptr<grpc::Server> server = builder.BuildAndStart();

    if (!server)
    {
        LOG_ERROR("{} failed to start on {}", service_name, address);
        Logger::Instance().Shutdown();
        return 1;
    }

    LOG_INFO("{} listening on {}", service_name, address);
    std::cout << service_name << " listening on " << address << std::endl;

#ifdef _WIN32
    g_server = std::move(server);
    std::signal(SIGINT, HandleSignal);
    std::signal(SIGTERM, HandleSignal);
    g_server->Wait();
    g_server.reset();
#else
    // SIGINT/SIGTERM are blocked above; wait for them on a dedicated thread
    // instead of calling Server::Shutdown from a signal handler, which can
    // deadlock gRPC.
    std::thread signal_thread([&server, &signals, &service_name]() {
        int signal = 0;
        sigwait(&signals, &signal);
        LOG_INFO("Received signal {}, shutting down {}", signal, service_name);
        server->Shutdown(std::chrono::system_clock::now() + std::chrono::seconds(5));
    });

    server->Wait();
    signal_thread.join();
#endif

    Logger::Instance().Shutdown();
    return 0;
}
