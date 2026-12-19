#include "SeasonReset.h"

#include "Logger.h"
#include "RedisPool.h"
#include "TimeUtil.h"

#include <nlohmann/json.hpp>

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

    std::mutex& StripeFor(uint32_t season_id, uint32_t step, uint64_t steam_id)
    {
        const std::string key = std::to_string(season_id) + ":" + std::to_string(step) + ":" +
                                std::to_string(steam_id);
        return *Stripes()[std::hash<std::string>{}(key) % kStripes];
    }

    // Redis 不可用时的进程内兜底表
    std::mutex g_memory_mutex;
    std::unordered_map<std::string, std::string> g_memory;

    std::string MemoryKey(uint32_t season_id, uint32_t step, uint64_t steam_id)
    {
        return SeasonReset::StepKey(season_id, step) + "|" + std::to_string(steam_id);
    }

    std::string FieldFor(uint64_t steam_id)
    {
        return steam_id == 0 ? std::string(SeasonReset::kSeasonScope) : std::to_string(steam_id);
    }
} // namespace

std::string SeasonReset::StepKey(uint32_t season_id, uint32_t step)
{
    return "season:reset:" + std::to_string(season_id) + ":" + std::to_string(step);
}

std::string SeasonReset::ProgressKey(uint32_t season_id)
{
    return "season:reset:" + std::to_string(season_id) + ":progress";
}

SeasonReset::StepGuard SeasonReset::Begin(uint64_t steam_id, uint32_t season_id, uint32_t step)
{
    StepGuard guard;
    guard.lock = std::unique_lock<std::mutex>(StripeFor(season_id, step, steam_id));

    const std::string field = FieldFor(steam_id);
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            auto value = RedisPool::Instance().HGet(StepKey(season_id, step), field);
            if (value.has_value())
            {
                guard.already_done = true;
                guard.result = *value;
                return guard;
            }
            return guard;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("赛季重置幂等查询失败，降级到进程内表: {}", e.what());
        }
    }

    std::lock_guard<std::mutex> lock(g_memory_mutex);
    const auto it = g_memory.find(MemoryKey(season_id, step, steam_id));
    if (it != g_memory.end())
    {
        guard.already_done = true;
        guard.result = it->second;
    }
    return guard;
}

bool SeasonReset::IsDone(uint64_t steam_id, uint32_t season_id, uint32_t step)
{
    const std::string field = FieldFor(steam_id);
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            return RedisPool::Instance().HExists(StepKey(season_id, step), field);
        }
        catch (const std::exception& e)
        {
            LOG_WARN("赛季重置幂等查询失败，降级到进程内表: {}", e.what());
        }
    }

    std::lock_guard<std::mutex> lock(g_memory_mutex);
    return g_memory.find(MemoryKey(season_id, step, steam_id)) != g_memory.end();
}

void SeasonReset::Finish(uint64_t steam_id, uint32_t season_id, uint32_t step, const std::string& result)
{
    const std::string key = StepKey(season_id, step);
    const std::string field = FieldFor(steam_id);

    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            if (RedisPool::Instance().HSet(key, field, result))
            {
                RedisPool::Instance().Expire(key, std::chrono::seconds(kStepTtlSeconds));
                return;
            }
        }
        catch (const std::exception& e)
        {
            LOG_WARN("赛季重置幂等写入失败，降级到进程内表: {}", e.what());
        }
    }

    std::lock_guard<std::mutex> lock(g_memory_mutex);
    g_memory[MemoryKey(season_id, step, steam_id)] = result;
}

SeasonReset::Progress SeasonReset::LoadProgress(uint32_t season_id)
{
    Progress progress;
    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            auto value = RedisPool::Instance().Get(ProgressKey(season_id));
            if (!value.has_value())
            {
                return progress;
            }
            const auto record = nlohmann::json::parse(*value);
            progress.last_completed_step = record.value("last_step", 0u);
            progress.state = record.value("state", std::string());
            progress.update_time = record.value("update_time", static_cast<uint64_t>(0));
            return progress;
        }
        catch (const std::exception& e)
        {
            LOG_WARN("赛季重置进度读取失败: {}", e.what());
        }
    }

    std::lock_guard<std::mutex> lock(g_memory_mutex);
    const auto it = g_memory.find(ProgressKey(season_id));
    if (it == g_memory.end())
    {
        return progress;
    }
    try
    {
        const auto record = nlohmann::json::parse(it->second);
        progress.last_completed_step = record.value("last_step", 0u);
        progress.state = record.value("state", std::string());
        progress.update_time = record.value("update_time", static_cast<uint64_t>(0));
    }
    catch (const std::exception&)
    {
        // 脏数据按未开始处理
    }
    return progress;
}

void SeasonReset::SaveProgress(uint32_t season_id, const Progress& progress)
{
    nlohmann::json record;
    record["last_step"] = progress.last_completed_step;
    record["state"] = progress.state;
    record["update_time"] = progress.update_time == 0 ? TimeUtil::NowSeconds() : progress.update_time;
    const std::string payload = record.dump();

    if (RedisPool::Instance().IsInitialized())
    {
        try
        {
            if (RedisPool::Instance().Set(ProgressKey(season_id), payload,
                                          std::chrono::seconds(kStepTtlSeconds)))
            {
                return;
            }
        }
        catch (const std::exception& e)
        {
            LOG_WARN("赛季重置进度写入失败，降级到进程内表: {}", e.what());
        }
    }

    std::lock_guard<std::mutex> lock(g_memory_mutex);
    g_memory[ProgressKey(season_id)] = payload;
}
