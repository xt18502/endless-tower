#include "Logger.h"
#include <iostream>
#include <vector>
#include <spdlog/sinks/stdout_color_sinks.h>

Logger& Logger::Instance()
{
    static Logger instance;
    return instance;
}

void Logger::Initialize(const std::string& service_name, const std::string& log_path)
{
    service_name_ = service_name;

    auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        log_path + "/" + service_name + ".log",
        1024 * 1024 * 10,
        3
    );

    std::vector<spdlog::sink_ptr> sinks{console_sink, file_sink};
    logger_ = std::make_shared<spdlog::logger>(service_name, sinks.begin(), sinks.end());
    logger_->set_level(spdlog::level::info);
    logger_->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] [%t] [%s:%#] %v");

    spdlog::register_logger(logger_);
    spdlog::set_default_logger(logger_);

    LOG_INFO("Logger initialized for service: {}", service_name);
}

void Logger::Shutdown()
{
    if (logger_)
    {
        logger_->flush();
        spdlog::drop(logger_->name());
    }
}