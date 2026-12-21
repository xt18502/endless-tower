#include "RedisPool.h"
#include "Logger.h"
#include <iterator>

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

    // sw::redis::Redis is thread-safe; a single shared client is the pool.
    (void)pool_size;

    sw::redis::ConnectionOptions options;
    options.host = host;
    options.port = port;
    if (!password.empty())
    {
        options.password = password;
    }
    options.db = db;

    try
    {
        pool_ = std::make_shared<sw::redis::Redis>(options);
        pool_->ping();
        LOG_INFO("Redis connection established");
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Failed to connect to Redis: {}", e.what());
        pool_.reset();
        return false;
    }
}

void RedisPool::Shutdown()
{
    if (pool_)
    {
        pool_.reset();
    }
    LOG_INFO("Redis pool shutdown");
}

std::shared_ptr<sw::redis::Redis> RedisPool::GetConnection()
{
    return pool_;
}

void RedisPool::ReturnConnection(std::shared_ptr<sw::redis::Redis> conn)
{
    (void)conn;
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
bool RedisPool::ZAdd(const std::string& key, double score, const std::string& member)
{
    try
    {
        if (!pool_) return false;
        pool_->zadd(key, member, score);
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZAdd error: {}", e.what());
        return false;
    }
}

std::vector<std::string> RedisPool::ZRange(const std::string& key, long long start, long long stop)
{
    std::vector<std::string> result;
    try
    {
        if (!pool_) return result;
        pool_->zrange(key, start, stop, std::back_inserter(result));
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRange error: {}", e.what());
    }
    return result;
}

std::optional<long long> RedisPool::ZRank(const std::string& key, const std::string& member)
{
    try
    {
        if (!pool_) return std::nullopt;
        return pool_->zrank(key, member);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRank error: {}", e.what());
        return std::nullopt;
    }
}
