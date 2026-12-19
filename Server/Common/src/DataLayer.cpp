#include "DataLayer.h"

#include "ConfigManager.h"
#include "DatabasePool.h"
#include "Logger.h"
#include "RedisPool.h"

#include <cstdlib>
#include <mutex>
#include <string>

namespace
{
    std::mutex g_mutex;
    bool g_attempted = false;
    bool g_database_ready = false;
    bool g_redis_ready = false;

    std::string EnvOr(const char* name, const std::string& fallback)
    {
        if (const char* value = std::getenv(name))
        {
            if (*value != '\0')
            {
                return value;
            }
        }
        return fallback;
    }
} // namespace

bool DataLayer::EnsureInitialized()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_attempted)
    {
        return g_database_ready;
    }
    g_attempted = true;

    auto& config = ConfigManager::Instance();
    if (!config.IsLoaded())
    {
        LOG_WARN("配置未加载，数据层跳过初始化（服务只能返回默认错误码）");
        return false;
    }

    const Json mysql = config.GetJson("database", "mysql");
    if (!mysql.is_object())
    {
        LOG_ERROR("配置缺少 database.mysql 段，数据层不可用");
        return false;
    }

    const std::string host = EnvOr("ENDLESS_TOWER_MYSQL_HOST", mysql.value("host", std::string("127.0.0.1")));
    const uint16_t port = static_cast<uint16_t>(mysql.value("port", 3306));
    const std::string user = EnvOr("ENDLESS_TOWER_MYSQL_USER", mysql.value("username", std::string("root")));
    const std::string password = EnvOr("ENDLESS_TOWER_MYSQL_PASSWORD", mysql.value("password", std::string()));
    const std::string database =
        EnvOr("ENDLESS_TOWER_MYSQL_DATABASE", mysql.value("database", std::string("endless_tower")));
    const uint32_t pool_size = mysql.value("pool_size", 8u);

    g_database_ready = DatabasePool::Instance().Initialize(host, port, user, password, database, pool_size);
    if (!g_database_ready)
    {
        LOG_ERROR("MySQL 不可用，依赖数据库的接口将返回 DATABASE_ERROR");
    }

    if (g_database_ready)
    {
        const Json redis = config.GetJson("database", "redis");
        const std::string redis_host =
            EnvOr("ENDLESS_TOWER_REDIS_HOST", redis.is_object() ? redis.value("host", std::string("127.0.0.1"))
                                                                : std::string("127.0.0.1"));
        const uint16_t redis_port =
            redis.is_object() ? static_cast<uint16_t>(redis.value("port", 6379)) : 6379;
        const std::string redis_password =
            EnvOr("ENDLESS_TOWER_REDIS_PASSWORD", redis.is_object() ? redis.value("password", std::string())
                                                                    : std::string());
        const int redis_db = redis.is_object() ? redis.value("db", 0) : 0;
        const uint32_t redis_pool = redis.is_object() ? redis.value("pool_size", 4u) : 4u;

        g_redis_ready = RedisPool::Instance().Initialize(redis_host, redis_port, redis_password, redis_db,
                                                         redis_pool);
        if (!g_redis_ready)
        {
            LOG_WARN("Redis 不可用，幂等键与编排进度将退化到进程内存储（重启即丢失）");
        }
    }

    LOG_INFO("数据层初始化完成：MySQL {}，Redis {}", g_database_ready ? "已连接" : "未连接",
             g_redis_ready ? "已连接" : "未连接");
    return g_database_ready;
}

bool DataLayer::DatabaseReady()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_database_ready;
}

bool DataLayer::RedisReady()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_redis_ready;
}
