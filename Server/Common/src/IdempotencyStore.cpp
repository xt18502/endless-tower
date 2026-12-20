#include "IdempotencyStore.h"

#include "Logger.h"
#include "RedisPool.h"

#include <chrono>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr size_t kStripes = 64;

    std::vector<std::unique_ptr<std::mutex>>& Stripes()
    {
        static std::vector<std::unique_ptr<std::mutex>> stripes = [] {
            std::vector<std::unique_ptr<std::mutex>> list;
            list.reserve(kStripes);
            for (size_t i = 0; i < kStripes; ++i)
            {
                list.push_back(std::make_unique<std::mutex>());
            }
            return list;
        }();
        return stripes;
    }

    std::mutex g_memory_mutex;
    std::unordered_map<std::string, std::string> g_memory;
} // namespace

bool IdempotencyStore::Lookup(const std::string& key, std::string& payload)
{
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            auto cached = RedisPool::Instance().Get(key);
            if (cached.has_value())
            {
                payload = *cached;
                return true;
            }
            return false;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("幂等查询失败，降级到进程内表: {}", e.what());
        }
    }

    std::lock_guard<std::mutex> lock(g_memory_mutex);
    const auto it = g_memory.find(key);
    if (it == g_memory.end())
    {
        return false;
    }
    payload = it->second;
    return true;
}

void IdempotencyStore::Save(const std::string& key, const std::string& payload, uint32_t ttl_seconds)
{
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            if (RedisPool::Instance().Set(key, payload, std::chrono::seconds(ttl_seconds)))
            {
                return;
            }
        }
        catch (const std::exception& e)
        {
            LOG_WARN("幂等写入失败，降级到进程内表: {}", e.what());
        }
    }

    std::lock_guard<std::mutex> lock(g_memory_mutex);
    g_memory[key] = payload;
}

std::unique_lock<std::mutex> IdempotencyStore::LockKey(const std::string& key)
{
    return std::unique_lock<std::mutex>(*Stripes()[std::hash<std::string>{}(key) % kStripes]);
}
