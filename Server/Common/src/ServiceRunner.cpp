#include "ServiceRunner.h"

#include "ConfigManager.h"
#include "DataLayer.h"
#include "Logger.h"
#include "SteamIdentity.h"

#include <grpcpp/health_check_service_interface.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <vector>

namespace
{
    std::atomic<bool> g_running{true};

    void HandleSignal(int)
    {
        g_running = false;
    }

    std::string FindConfigPath(int argc, char** argv)
    {
        for (int i = 1; i + 1 < argc; ++i)
        {
            if (std::string(argv[i]) == "--config")
            {
                return argv[i + 1];
            }
        }

        if (const char* env = std::getenv("ENDLESS_TOWER_CONFIG"))
        {
            if (*env != '\0')
            {
                return env;
            }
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
        return std::string();
    }

    uint16_t ParsePortOverride(int argc, char** argv, uint16_t default_port)
    {
        for (int i = 1; i + 1 < argc; ++i)
        {
            if (std::string(argv[i]) == "--port")
            {
                int port = std::atoi(argv[i + 1]);
                if (port > 0 && port <= 65535)
                {
                    return static_cast<uint16_t>(port);
                }
            }
        }
        return default_port;
    }
} // namespace

int ServiceRunner::Run(const ServiceOptions& options, int argc, char** argv)
{
    std::string log_dir = "logs";
    if (const char* env = std::getenv("ENDLESS_TOWER_LOG_DIR"))
    {
        if (*env != '\0')
        {
            log_dir = env;
        }
    }

    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    Logger::Instance().Initialize(options.name, log_dir);
    LOG_INFO("{} starting", options.name);

    std::string config_path = FindConfigPath(argc, argv);
    uint16_t port = options.default_port;
    std::string host = options.default_host;

    if (!config_path.empty() && ConfigManager::Instance().Initialize(config_path))
    {
        port = ConfigManager::Instance().GetServicePort(options.name, port);
        host = ConfigManager::Instance().GetServiceHost(options.name, host);
    }
    else
    {
        LOG_WARN("{} config not loaded, fallback to default port {}", options.name, port);
    }

    port = ParsePortOverride(argc, argv, port);
    if (port == 0)
    {
        LOG_ERROR("{} listen port is not configured", options.name);
        return 1;
    }

    std::string address = host + ":" + std::to_string(port);
    grpc::EnableDefaultHealthCheckService(true);

    // 数据层（MySQL/Redis）统一初始化，各服务不再各写一份
    DataLayer::EnsureInitialized();

    grpc::ServerBuilder builder;
    builder.AddListeningPort(address, grpc::InsecureServerCredentials());
    builder.SetMaxReceiveMessageSize(16 * 1024 * 1024);
    builder.SetMaxSendMessageSize(16 * 1024 * 1024);

    // 身份一致性校验统一注册到这里：八个 gRPC 服务自动生效，不需要每个服务单独接入
    std::vector<std::unique_ptr<grpc::experimental::ServerInterceptorFactoryInterface>> interceptors;
    interceptors.push_back(SteamIdentity::CreateInterceptorFactory());
    builder.experimental().SetInterceptorCreators(std::move(interceptors));

    if (options.register_services)
    {
        options.register_services(builder);
    }

    std::unique_ptr<grpc::Server> server = builder.BuildAndStart();
    if (!server)
    {
        LOG_ERROR("{} failed to bind {} (port may be in use)", options.name, address);
        return 1;
    }

    LOG_INFO("{} listening on {}", options.name, address);

    std::thread started_thread;
    if (options.on_started)
    {
        started_thread = std::thread(options.on_started);
    }

    g_running = true;
    std::signal(SIGINT, HandleSignal);
#ifdef SIGTERM
    std::signal(SIGTERM, HandleSignal);
#endif

    std::thread shutdown_watcher([&server] {
        while (g_running.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        server->Shutdown();
    });

    server->Wait();
    g_running = false;
    if (shutdown_watcher.joinable())
    {
        shutdown_watcher.join();
    }
    if (started_thread.joinable())
    {
        started_thread.join();
    }

    LOG_INFO("{} stopped", options.name);
    Logger::Instance().Shutdown();
    return 0;
}
