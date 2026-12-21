#pragma once

#include <spdlog/spdlog.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <memory>
#include <string>

class Logger
{
public:
    static Logger& Instance();

    void Initialize(const std::string& service_name, const std::string& log_path);
    void Shutdown();

    std::shared_ptr<spdlog::logger> GetLogger()
    {
        // 日志系统尚未初始化时回退到默认控制台 logger，避免启动早期空指针
        if (!logger_)
        {
            logger_ = spdlog::default_logger();
        }
        return logger_;
    }

private:
    Logger() = default;
    ~Logger() = default;
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    std::shared_ptr<spdlog::logger> logger_;
    std::string service_name_;
};

#define LOG_INFO(...) Logger::Instance().GetLogger()->info(__VA_ARGS__)
#define LOG_WARN(...) Logger::Instance().GetLogger()->warn(__VA_ARGS__)
#define LOG_ERROR(...) Logger::Instance().GetLogger()->error(__VA_ARGS__)
#define LOG_DEBUG(...) Logger::Instance().GetLogger()->debug(__VA_ARGS__)