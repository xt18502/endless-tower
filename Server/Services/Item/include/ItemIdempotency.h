#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// 道具服务的幂等记录。
//
// 约束：item_instance / player_inventory / player_currency 三张表是共享契约，不能新增
// operation_log 表，所以幂等记录放在 Redis（key: item:idem:{steam_id}:{业务单号}），
// 值为 {"h": 参数指纹, "r": base64(响应 protobuf)}，TTL 默认 7 天；
// Redis 不可用时退化为进程内表（单实例开发环境可用，多实例需要 Redis）。
class ItemIdempotency
{
public:
    enum class Lookup
    {
        Miss,     // 首次请求
        Hit,      // 重复请求，参数一致
        Conflict, // 同一个幂等键但参数不同
    };

    void Initialize(int ttl_seconds);

    // 同一个幂等键加锁串行化，避免并发同键请求同时穿透到数据库
    std::unique_lock<std::mutex> LockKey(uint64_t steam_id, const std::string& key);

    Lookup Find(uint64_t steam_id, const std::string& key, const std::string& params_hash,
                std::string& response_bytes);

    void Save(uint64_t steam_id, const std::string& key, const std::string& params_hash,
              const std::string& response_bytes);

    bool RedisActive() const { return redis_active_.load(); }

private:
    struct Record
    {
        std::string hash;
        std::string response;
        int64_t expire_at = 0;
    };

    static std::string BuildKey(uint64_t steam_id, const std::string& key);
    std::mutex& StripeFor(uint64_t steam_id, const std::string& key);

    int ttl_seconds_ = 7 * 24 * 3600;
    std::atomic<bool> redis_active_{false};

    std::mutex memory_mutex_;
    std::unordered_map<std::string, Record> memory_;

    std::vector<std::unique_ptr<std::mutex>> stripes_;
};
