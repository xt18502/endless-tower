#pragma once

#include <sw/redis++/redis++.h>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <optional>

class RedisPool
{
public:
    static RedisPool& Instance();

    bool Initialize(const std::string& host, uint16_t port, const std::string& password,
                    int db, uint32_t pool_size);
    void Shutdown();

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

    // 有序集合，供赛季排行榜使用
    bool ZAdd(const std::string& key, double score, const std::string& member);
    std::vector<std::string> ZRange(const std::string& key, long long start, long long stop);
    std::optional<long long> ZRank(const std::string& key, const std::string& member);

private:
    RedisPool() = default;
    ~RedisPool() = default;
    RedisPool(const RedisPool&) = delete;
    RedisPool& operator=(const RedisPool&) = delete;

    std::vector<std::shared_ptr<sw::redis::Redis>> connections_;
    std::mutex mutex_;
    uint32_t pool_size_ = 0;
    std::string host_;
    uint16_t port_ = 0;
};