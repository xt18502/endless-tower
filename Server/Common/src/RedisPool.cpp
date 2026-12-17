#include "RedisPool.h"
#include "Logger.h"

RedisPool& RedisPool::Instance()
{
    static RedisPool instance;
    return instance;
}

bool RedisPool::Initialize(const std::string& host, uint16_t port, const std::string& password,
                          int db, uint32_t pool_size)
{
    host_ = host;
    port_ = port;

    sw::redis::RedisPool::options options;
    options.host = host;
    options.port = port;
    if (!password.empty())
    {
        options.password = password;
    }
    options.db = db;
    options.pool_size = pool_size;

    pool_ = new sw::redis::RedisPool(options);

    try
    {
        auto redis = pool_->get();
        redis.ping();
        LOG_INFO("Redis connection established");
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Failed to connect to Redis: {}", e.what());
        return false;
    }
}

void RedisPool::Shutdown()
{
    if (pool_)
    {
        delete pool_;
        pool_ = nullptr;
    }
    LOG_INFO("Redis pool shutdown");
}

std::shared_ptr<sw::redis::Redis> RedisPool::GetConnection()
{
    if (!pool_) return nullptr;
    return std::make_shared<sw::redis::Redis>(pool_->get());
}

void RedisPool::ReturnConnection(std::shared_ptr<sw::redis::Redis> conn)
{
}

bool RedisPool::Set(const std::string& key, const std::string& value)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        conn->set(key, value);
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis Set error: {}", e.what());
        return false;
    }
}

bool RedisPool::Set(const std::string& key, const std::string& value, std::chrono::seconds ttl)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        conn->set(key, value, std::chrono::seconds(ttl));
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis Set with TTL error: {}", e.what());
        return false;
    }
}

std::optional<std::string> RedisPool::Get(const std::string& key)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return std::nullopt;
        return conn->get(key);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis Get error: {}", e.what());
        return std::nullopt;
    }
}

bool RedisPool::Del(const std::string& key)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        return conn->del(key) > 0;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis Del error: {}", e.what());
        return false;
    }
}

bool RedisPool::Exists(const std::string& key)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        return conn->exists(key) > 0;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis Exists error: {}", e.what());
        return false;
    }
}

bool RedisPool::Expire(const std::string& key, std::chrono::seconds ttl)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        return conn->expire(key, ttl);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis Expire error: {}", e.what());
        return false;
    }
}

bool RedisPool::HSet(const std::string& key, const std::string& field, const std::string& value)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        return conn->hset(key, field, value) > 0;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis HSet error: {}", e.what());
        return false;
    }
}

std::optional<std::string> RedisPool::HGet(const std::string& key, const std::string& field)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return std::nullopt;
        return conn->hget(key, field);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis HGet error: {}", e.what());
        return std::nullopt;
    }
}

bool RedisPool::HDel(const std::string& key, const std::string& field)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        return conn->hdel(key, field) > 0;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis HDel error: {}", e.what());
        return false;
    }
}

bool RedisPool::HExists(const std::string& key, const std::string& field)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return false;
        return conn->hexists(key, field);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis HExists error: {}", e.what());
        return false;
    }
}

long long RedisPool::Incr(const std::string& key)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return 0;
        return conn->incr(key);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis Incr error: {}", e.what());
        return 0;
    }
}

long long RedisPool::IncrBy(const std::string& key, long long increment)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return 0;
        return conn->incrby(key, increment);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis IncrBy error: {}", e.what());
        return 0;
    }
}