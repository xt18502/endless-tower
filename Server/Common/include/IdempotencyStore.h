#pragma once

#include <cstdint>
#include <mutex>
#include <string>

// 业务幂等记录（Redis 优先，进程内表兜底）。
//
// 用法：同一业务键先 LockKey 串行化并发请求，Lookup 命中则直接回放上次结果，
// 执行成功后 Save 写入结果（JSON 字符串），失败路径不要 Save，便于客户端重试。
// Redis key 由调用方给出（例如 levelup:* / skill:upgrade:*），TTL 由调用方决定。
namespace IdempotencyStore
{
    // 查询是否已有结果；命中时把上次的结果写入 payload
    bool Lookup(const std::string& key, std::string& payload);

    // 写入幂等结果（Redis 不可用时落进程内表，进程重启即失效）
    void Save(const std::string& key, const std::string& payload, uint32_t ttl_seconds);

    // 同一个键加锁，避免并发同键请求同时穿透到数据库
    std::unique_lock<std::mutex> LockKey(const std::string& key);
} // namespace IdempotencyStore
