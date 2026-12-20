#pragma once

#include <cstdint>
#include <string>

namespace TimeUtil
{
    // 当前 Unix 时间戳（秒）
    uint64_t NowSeconds();

    // 当前 Unix 时间戳（毫秒）
    uint64_t NowMillis();

    // 时间戳格式化为本地时间字符串，format 采用 strftime 语法
    std::string FormatTime(uint64_t timestamp_seconds, const char* format = "%Y-%m-%d %H:%M:%S");

    // 解析本地时间字符串为 Unix 时间戳，失败返回 0
    uint64_t ParseTime(const std::string& text, const char* format = "%Y-%m-%d %H:%M:%S");

    // 判断时间戳是否已过期，expire_at 为 0 表示永不过期
    bool IsExpired(uint64_t expire_at_seconds);

    // 把时间戳规整到当天 00:00:00（本地时区）
    uint64_t StartOfDay(uint64_t timestamp_seconds);
}

// 兼容既有服务代码中的全局调用
inline uint64_t GetCurrentTimestamp()
{
    return TimeUtil::NowSeconds();
}
