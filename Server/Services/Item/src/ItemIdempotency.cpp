#include "ItemIdempotency.h"

#include "Codec.h"
#include "Logger.h"
#include "RedisPool.h"
#include "TimeUtil.h"

#include <nlohmann/json.hpp>

#include <functional>

namespace
{
    constexpr size_t kStripes = 64;
    constexpr const char* kKeyPrefix = "item:idem:";
} // namespace

void ItemIdempotency::Initialize(int ttl_seconds)
{
    ttl_seconds_ = ttl_seconds > 0 ? ttl_seconds : 7 * 24 * 3600;

    stripes_.clear();
    stripes_.reserve(kStripes);
    for (size_t i = 0; i < kStripes; ++i)
    {
        stripes_.push_back(std::make_unique<std::mutex>());
    }

    redis_active_ = RedisPool::Instance().IsInitialized();
    if (!redis_active_)
    {
        LOG_WARN("Redis 不可用，幂等记录退化为进程内表（重启即失效，多实例场景不可用）");
    }
}

std::string ItemIdempotency::BuildKey(uint64_t steam_id, const std::string& key)
{
    return std::string(kKeyPrefix) + std::to_string(steam_id) + ":" + key;
}

std::mutex& ItemIdempotency::StripeFor(uint64_t steam_id, const std::string& key)
{
    const size_t index = std::hash<std::string>{}(BuildKey(steam_id, key)) % stripes_.size();
    return *stripes_[index];
}

std::unique_lock<std::mutex> ItemIdempotency::LockKey(uint64_t steam_id, const std::string& key)
{
    return std::unique_lock<std::mutex>(StripeFor(steam_id, key));
}

ItemIdempotency::Lookup ItemIdempotency::Find(uint64_t steam_id, const std::string& key,
                                              const std::string& params_hash,
                                              std::string& response_bytes)
{
    const std::string full_key = BuildKey(steam_id, key);

    if (redis_active_)
    {
        try
        {
            auto value = RedisPool::Instance().Get(full_key);
            if (value.has_value())
            {
                const auto record = nlohmann::json::parse(*value);
                if (record.value("h", std::string()) != params_hash)
                {
                    return Lookup::Conflict;
                }
                std::string decoded;
                if (Codec::Base64Decode(record.value("r", std::string()), decoded))
                {
                    response_bytes = std::move(decoded);
                    return Lookup::Hit;
                }
            }
            return Lookup::Miss;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("Redis 幂等查询失败，降级到进程内表: {}", e.what());
            redis_active_ = false;
        }
    }

    const int64_t now = static_cast<int64_t>(TimeUtil::NowSeconds());
    std::lock_guard<std::mutex> lock(memory_mutex_);
    const auto it = memory_.find(full_key);
    if (it == memory_.end())
    {
        return Lookup::Miss;
    }
    if (it->second.expire_at <= now)
    {
        memory_.erase(it);
        return Lookup::Miss;
    }
    if (it->second.hash != params_hash)
    {
        return Lookup::Conflict;
    }
    response_bytes = it->second.response;
    return Lookup::Hit;
}

void ItemIdempotency::Save(uint64_t steam_id, const std::string& key, const std::string& params_hash,
                           const std::string& response_bytes)
{
    const std::string full_key = BuildKey(steam_id, key);

    if (redis_active_)
    {
        try
        {
            nlohmann::json record;
            record["h"] = params_hash;
            record["r"] = Codec::Base64Encode(response_bytes);
            if (RedisPool::Instance().Set(full_key, record.dump(), std::chrono::seconds(ttl_seconds_)))
            {
                return;
            }
        }
        catch (const std::exception& e)
        {
            LOG_WARN("Redis 幂等写入失败，降级到进程内表: {}", e.what());
            redis_active_ = false;
        }
    }

    const int64_t now = static_cast<int64_t>(TimeUtil::NowSeconds());
    std::lock_guard<std::mutex> lock(memory_mutex_);
    // 顺带清理过期记录，避免进程内表无限增长
    for (auto it = memory_.begin(); it != memory_.end();)
    {
        if (it->second.expire_at <= now)
        {
            it = memory_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    Record& record = memory_[full_key];
    record.hash = params_hash;
    record.response = response_bytes;
    record.expire_at = now + ttl_seconds_;
}
