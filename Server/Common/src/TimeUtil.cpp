#include "TimeUtil.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace TimeUtil
{
namespace
{
    std::tm ToLocalTm(uint64_t timestamp_seconds)
    {
        std::time_t t = static_cast<std::time_t>(timestamp_seconds);
        std::tm tm_value{};
#ifdef _WIN32
        localtime_s(&tm_value, &t);
#else
        localtime_r(&t, &tm_value);
#endif
        return tm_value;
    }
}

uint64_t NowSeconds()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

uint64_t NowMillis()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

std::string FormatTime(uint64_t timestamp_seconds, const char* format)
{
    std::tm tm_value = ToLocalTm(timestamp_seconds);
    char buffer[128] = {0};
    if (std::strftime(buffer, sizeof(buffer), format, &tm_value) == 0)
    {
        return std::string();
    }
    return std::string(buffer);
}

uint64_t ParseTime(const std::string& text, const char* format)
{
    std::tm tm_value{};
    std::istringstream stream(text);
    stream >> std::get_time(&tm_value, format);
    if (stream.fail())
    {
        return 0;
    }
    tm_value.tm_isdst = -1;
    std::time_t t = std::mktime(&tm_value);
    if (t < 0)
    {
        return 0;
    }
    return static_cast<uint64_t>(t);
}

bool IsExpired(uint64_t expire_at_seconds)
{
    if (expire_at_seconds == 0)
    {
        return false;
    }
    return NowSeconds() >= expire_at_seconds;
}

uint64_t StartOfDay(uint64_t timestamp_seconds)
{
    std::tm tm_value = ToLocalTm(timestamp_seconds);
    tm_value.tm_hour = 0;
    tm_value.tm_min = 0;
    tm_value.tm_sec = 0;
    tm_value.tm_isdst = -1;
    std::time_t t = std::mktime(&tm_value);
    return t < 0 ? 0 : static_cast<uint64_t>(t);
}
} // namespace TimeUtil
