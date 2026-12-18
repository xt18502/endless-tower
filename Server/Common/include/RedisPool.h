#pragma once

#include <sw/redis++/redis++.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class RedisPool
{
public:
    static RedisPool& Instance();

    bool Initialize(const std::string& host, uint16_t port, const std::string& password,
                    int db, uint32_t pool_size);
    void Shutdown();
    bool IsInitialized() const { return redis_ != nullptr; }

    // 连接由 shared_ptr 托管，析构时自动归还到连接池
    std::shared_ptr<sw::redis::Redis> GetConnection();
    void ReturnConnection(std::shared_ptr<sw::redis::Redis> conn);

    bool Set(const std::string& key, const std::string& value);
    bool Set(const std::string& key, const std::string& value, std::chrono::seconds ttl);
    std::optional<std::string> Get(const std::string& key);
    bool Del(const std::string& key);
    bool Exists(const std::string& key);
    bool Expire(const std::string& key, std::chrono::seconds ttl);

    bool HSet(const std::string& key, const std::string& field, const std::string& value);
    std::optional<std::string> HGet(const std::string& key, const std::string& field);
    bool HDel(const std::string& key, const std::string& field);
    bool HExists(const std::string& key, const std::string& field);

    long long Incr(const std::string& key);
    long long IncrBy(const std::string& key, long long increment);

    // 有序集合（排行榜）
    long long ZAdd(const std::string& key, double score, const std::string& member);
    long long ZRem(const std::string& key, const std::string& member);
    std::optional<double> ZScore(const std::string& key, const std::string& member);
    double ZIncrBy(const std::string& key, double increment, const std::string& member);
    long long ZCard(const std::string& key);
    long long ZCount(const std::string& key, double min_score, double max_score);
    std::vector<std::string> ZRange(const std::string& key, long long start, long long stop);
    std::vector<std::pair<std::string, double>> ZRangeWithScores(const std::string& key,
                                                                 long long start, long long stop);
    std::vector<std::string> ZRevRange(const std::string& key, long long start, long long stop);
    std::vector<std::pair<std::string, double>> ZRevRangeWithScores(const std::string& key,
                                                                    long long start, long long stop);
    std::vector<std::string> ZRangeByScore(const std::string& key, double min_score, double max_score);
    std::optional<long long> ZRank(const std::string& key, const std::string& member);
    std::optional<long long> ZRevRank(const std::string& key, const std::string& member);

private:
    RedisPool() = default;
    ~RedisPool() = default;
    RedisPool(const RedisPool&) = delete;
    RedisPool& operator=(const RedisPool&) = delete;

    // sw::redis::Redis 内部自带连接池且线程安全，多个线程可共享同一实例
    std::shared_ptr<sw::redis::Redis> redis_;
    std::string host_;
    uint16_t port_ = 0;
};
