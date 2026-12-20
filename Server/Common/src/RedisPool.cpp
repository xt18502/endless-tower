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

    sw::redis::ConnectionOptions connection_options;
    connection_options.host = host;
    connection_options.port = port;
    connection_options.db = db;
    if (!password.empty())
    {
        connection_options.password = password;
    }

    sw::redis::ConnectionPoolOptions options;
    options.size = pool_size == 0 ? 1 : pool_size;
    options.wait_timeout = std::chrono::milliseconds(2000);
    options.connection_idle_time = std::chrono::seconds(60);
    options.connection_lifetime = std::chrono::seconds(0);

    try
    {
        redis_ = std::make_shared<sw::redis::Redis>(connection_options, options);
        redis_->ping();
        LOG_INFO("Redis connection established: {}:{}", host, port);
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Failed to connect to Redis: {}", e.what());
        redis_.reset();
        return false;
    }
}

void RedisPool::Shutdown()
{
    redis_.reset();
    LOG_INFO("Redis pool shutdown");
}

std::shared_ptr<sw::redis::Redis> RedisPool::GetConnection()
{
    return redis_;
}

void RedisPool::ReturnConnection(std::shared_ptr<sw::redis::Redis> conn)
{
    // 连接随 shared_ptr 释放自动归还，这里只用于显式提前归还
    conn.reset();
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
        conn->set(key, value, ttl);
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

long long RedisPool::ZAdd(const std::string& key, double score, const std::string& member)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return 0;
        return conn->zadd(key, member, score);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZAdd error: {}", e.what());
        return 0;
    }
}

long long RedisPool::ZRem(const std::string& key, const std::string& member)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return 0;
        return conn->zrem(key, member);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRem error: {}", e.what());
        return 0;
    }
}

std::optional<double> RedisPool::ZScore(const std::string& key, const std::string& member)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return std::nullopt;
        return conn->zscore(key, member);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZScore error: {}", e.what());
        return std::nullopt;
    }
}

double RedisPool::ZIncrBy(const std::string& key, double increment, const std::string& member)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return 0.0;
        return conn->zincrby(key, increment, member);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZIncrBy error: {}", e.what());
        return 0.0;
    }
}

long long RedisPool::ZCard(const std::string& key)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return 0;
        return conn->zcard(key);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZCard error: {}", e.what());
        return 0;
    }
}

long long RedisPool::ZCount(const std::string& key, double min_score, double max_score)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return 0;
        return conn->zcount(key, sw::redis::BoundedInterval<double>(
                                     min_score, max_score, sw::redis::BoundType::CLOSED));
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZCount error: {}", e.what());
        return 0;
    }
}

std::vector<std::string> RedisPool::ZRange(const std::string& key, long long start, long long stop)
{
    std::vector<std::string> result;
    try
    {
        auto conn = GetConnection();
        if (!conn) return result;
        conn->zrange(key, start, stop, std::back_inserter(result));
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRange error: {}", e.what());
    }
    return result;
}

std::vector<std::pair<std::string, double>> RedisPool::ZRangeWithScores(const std::string& key,
                                                                        long long start, long long stop)
{
    std::vector<std::pair<std::string, double>> result;
    try
    {
        auto conn = GetConnection();
        if (!conn) return result;
        conn->zrange(key, start, stop, std::back_inserter(result));
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRangeWithScores error: {}", e.what());
    }
    return result;
}

std::vector<std::string> RedisPool::ZRevRange(const std::string& key, long long start, long long stop)
{
    std::vector<std::string> result;
    try
    {
        auto conn = GetConnection();
        if (!conn) return result;
        conn->zrevrange(key, start, stop, std::back_inserter(result));
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRevRange error: {}", e.what());
    }
    return result;
}

std::vector<std::pair<std::string, double>> RedisPool::ZRevRangeWithScores(const std::string& key,
                                                                           long long start, long long stop)
{
    std::vector<std::pair<std::string, double>> result;
    try
    {
        auto conn = GetConnection();
        if (!conn) return result;
        conn->zrevrange(key, start, stop, std::back_inserter(result));
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRevRangeWithScores error: {}", e.what());
    }
    return result;
}

std::vector<std::string> RedisPool::ZRangeByScore(const std::string& key, double min_score, double max_score)
{
    std::vector<std::string> result;
    try
    {
        auto conn = GetConnection();
        if (!conn) return result;
        conn->zrangebyscore(key,
                            sw::redis::BoundedInterval<double>(
                                min_score, max_score, sw::redis::BoundType::CLOSED),
                            std::back_inserter(result));
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRangeByScore error: {}", e.what());
    }
    return result;
}

std::optional<long long> RedisPool::ZRank(const std::string& key, const std::string& member)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return std::nullopt;
        return conn->zrank(key, member);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRank error: {}", e.what());
        return std::nullopt;
    }
}

std::optional<long long> RedisPool::ZRevRank(const std::string& key, const std::string& member)
{
    try
    {
        auto conn = GetConnection();
        if (!conn) return std::nullopt;
        return conn->zrevrank(key, member);
    }
    catch (const std::exception& e)
    {
        LOG_ERROR("Redis ZRevRank error: {}", e.what());
        return std::nullopt;
    }
}
