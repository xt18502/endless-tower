#include "Codec.h"
#include "CommonDef.h"
#include "ConfigManager.h"
#include "GatewayServer.h"
#include "Logger.h"
#include "RedisPool.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <thread>
#include <unordered_map>

namespace
{
    std::atomic<bool> g_running{true};

    void HandleSignal(int)
    {
        g_running = false;
    }

    std::string EnvOrEmpty(const char* name)
    {
        if (const char* value = std::getenv(name))
        {
            if (*value != '\0')
            {
                return value;
            }
        }
        return std::string();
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
        for (const auto& candidate : {"Config/service_config.json",
                                      "../Config/service_config.json",
                                      "../../Config/service_config.json"})
        {
            if (std::filesystem::exists(candidate))
            {
                return candidate;
            }
        }
        return std::string();
    }

    std::unordered_map<std::string, std::string> DefaultServiceTargets()
    {
        return {
            {"CharacterGrowthService", "127.0.0.1:" + std::to_string(ServicePort::CHARACTER_GROWTH)},
            {"SkillSystemService", "127.0.0.1:" + std::to_string(ServicePort::SKILL_SYSTEM)},
            {"TowerClimbService", "127.0.0.1:" + std::to_string(ServicePort::TOWER_CLIMB)},
            {"SkillResonanceService", "127.0.0.1:" + std::to_string(ServicePort::SKILL_RESONANCE)},
            {"SeasonService", "127.0.0.1:" + std::to_string(ServicePort::SEASON)},
            {"TradingService", "127.0.0.1:" + std::to_string(ServicePort::TRADING)},
            {"SteamService", "127.0.0.1:" + std::to_string(ServicePort::STEAM)},
            {"AntiCheatService", "127.0.0.1:" + std::to_string(ServicePort::ANTI_CHEAT)},
            {"ItemService", "127.0.0.1:" + std::to_string(ServicePort::ITEM)},
        };
    }
} // namespace

int main(int argc, char** argv)
{
    std::string log_dir = "logs";
    if (const char* env = std::getenv("ENDLESS_TOWER_LOG_DIR"))
    {
        if (*env != '\0') log_dir = env;
    }
    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    Logger::Instance().Initialize("Gateway", log_dir);

    auto& config = ConfigManager::Instance();
    const std::string config_path = FindConfigPath(argc, argv);
    if (config_path.empty() || !config.Initialize(config_path))
    {
        LOG_ERROR("Gateway 启动失败：未找到可用配置 {}", config_path);
        Logger::Instance().Shutdown();
        return 1;
    }

    gateway::GatewayOptions options;
    options.listen_host = config.GetServiceHost("Gateway", "0.0.0.0");
    options.listen_port = config.GetServicePort("Gateway", ServicePort::GATEWAY);

    // 凭据只从配置/环境变量读取，代码中不出现明文密钥
    options.jwt_secret = config.GetString("gateway", "jwt_secret", "");
    if (!EnvOrEmpty("ENDLESS_TOWER_JWT_SECRET").empty())
    {
        options.jwt_secret = EnvOrEmpty("ENDLESS_TOWER_JWT_SECRET");
    }
    options.token_ttl_seconds = config.GetInt32("gateway", "token_ttl_seconds", 7200);
    options.rate_limit_per_second = config.GetInt32("gateway", "rate_limit_per_second", 30);
    options.rate_limit_burst = config.GetInt32("gateway", "rate_limit_burst", 60);
    options.replay_window_seconds = config.GetInt32("gateway", "replay_window_seconds", 300);
    options.rpc_timeout_ms = config.GetInt32("gateway", "rpc_timeout_ms", 5000);
    options.allow_mock_ticket = config.GetBool("gateway", "allow_mock_ticket", true);
    options.steam_app_id = config.GetUint32("gateway", "steam_app_id", 0);
    if (options.steam_app_id == 0)
    {
        options.steam_app_id = config.GetUint32("steam", "app_id", 0);
    }
    // Steam Web API 票据校验：密钥只从环境变量或配置读取，代码里不落明文
    options.steam_web_api_key = config.GetString("steam", "web_api_key", "");
    if (options.steam_web_api_key.empty())
    {
        options.steam_web_api_key = config.GetString("gateway", "steam_web_api_key", "");
    }
    if (!EnvOrEmpty("ENDLESS_TOWER_STEAM_WEB_API_KEY").empty())
    {
        options.steam_web_api_key = EnvOrEmpty("ENDLESS_TOWER_STEAM_WEB_API_KEY");
    }
    else if (!EnvOrEmpty("STEAM_WEB_API_KEY").empty())
    {
        options.steam_web_api_key = EnvOrEmpty("STEAM_WEB_API_KEY");
    }
    options.steam_web_api_base =
        config.GetString("steam", "web_api_base", "https://api.steampowered.com");
    if (!EnvOrEmpty("ENDLESS_TOWER_STEAM_WEB_API_BASE").empty())
    {
        options.steam_web_api_base = EnvOrEmpty("ENDLESS_TOWER_STEAM_WEB_API_BASE");
    }
    options.steam_web_api_timeout_ms = config.GetInt32("steam", "web_api_timeout_ms", 5000);
    if (const std::string timeout_env = EnvOrEmpty("ENDLESS_TOWER_STEAM_WEB_API_TIMEOUT_MS");
        !timeout_env.empty())
    {
        try
        {
            options.steam_web_api_timeout_ms = std::stoi(timeout_env);
        }
        catch (const std::exception&)
        {
            LOG_WARN("ENDLESS_TOWER_STEAM_WEB_API_TIMEOUT_MS={} 不是整数，沿用 {}ms", timeout_env,
                     options.steam_web_api_timeout_ms);
        }
    }

    options.services = DefaultServiceTargets();
    const Json service_overrides = config.GetJson("gateway", "services");
    if (service_overrides.is_object())
    {
        for (auto it = service_overrides.begin(); it != service_overrides.end(); ++it)
        {
            if (it.value().is_string())
            {
                options.services[it.key()] = it.value().get<std::string>();
            }
        }
    }

    if (options.jwt_secret.empty())
    {
        if (!options.allow_mock_ticket)
        {
            LOG_ERROR("Gateway 启动失败：生产模式必须配置 gateway.jwt_secret 或 ENDLESS_TOWER_JWT_SECRET");
            Logger::Instance().Shutdown();
            return 1;
        }
        options.jwt_secret = Codec::RandomHex(32);
        LOG_WARN("gateway.jwt_secret 未配置，已生成临时密钥（重启后旧 token 失效，仅供开发）");
    }
    if (options.jwt_secret.find("change-me") != std::string::npos)
    {
        LOG_WARN("检测到开发期 JWT 密钥占位，生产环境务必通过 ENDLESS_TOWER_JWT_SECRET 注入");
    }
    if (options.steam_web_api_key.empty())
    {
        LOG_WARN("未配置 Steam Web API 密钥（steam.web_api_key / ENDLESS_TOWER_STEAM_WEB_API_KEY）："
                 "当前只接受开发期 mock:/dev: 票据，真实票据一律拒绝；生产环境必须注入密钥");
    }
    else
    {
        LOG_INFO("Steam 票据校验已接入 Web API：app_id={} base={} timeout={}ms",
                 options.steam_app_id, options.steam_web_api_base, options.steam_web_api_timeout_ms);
        if (options.allow_mock_ticket)
        {
            LOG_WARN("gateway.allow_mock_ticket=true：mock 票据仍可用，生产环境请关闭");
        }
        if (options.steam_app_id == 0)
        {
            LOG_ERROR("Steam Web API 已配置密钥但 app_id=0，真实票据校验会全部失败（配置 steam.app_id）");
        }
    }

    gateway::GatewayServer server(options);

    // 防重放优先用 Redis 做跨实例去重；Redis 不可用时网关自动降级为进程内集合
    const Json redis_config = config.GetJson("database", "redis");
    if (redis_config.is_object())
    {
        std::string redis_host = redis_config.value("host", std::string("127.0.0.1"));
        uint16_t redis_port = static_cast<uint16_t>(redis_config.value("port", 6379));
        std::string redis_password = redis_config.value("password", std::string());
        const int redis_db = redis_config.value("db", 0);
        if (!EnvOrEmpty("ENDLESS_TOWER_REDIS_HOST").empty())
        {
            redis_host = EnvOrEmpty("ENDLESS_TOWER_REDIS_HOST");
        }
        if (!EnvOrEmpty("ENDLESS_TOWER_REDIS_PASSWORD").empty())
        {
            redis_password = EnvOrEmpty("ENDLESS_TOWER_REDIS_PASSWORD");
        }
        RedisPool::Instance().Initialize(redis_host, redis_port, redis_password, redis_db, 4);
    }

    std::string start_error;
    if (!server.Start(start_error))
    {
        LOG_ERROR("Gateway 启动失败：{}", start_error);
        Logger::Instance().Shutdown();
        return 1;
    }

    std::signal(SIGINT, HandleSignal);
#ifdef SIGTERM
    std::signal(SIGTERM, HandleSignal);
#endif
#ifndef _WIN32
    // 客户端在握手后立刻断开时，向已关闭的 socket 写 hello 会触发 SIGPIPE；
    // 默认动作会直接杀掉整个网关进程，这里忽略，由发送失败路径关闭单条连接。
    std::signal(SIGPIPE, SIG_IGN);
#endif

    while (g_running.load())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    server.Stop();
    Logger::Instance().Shutdown();
    return 0;
}
