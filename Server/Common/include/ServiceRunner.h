#pragma once

#include <grpcpp/grpcpp.h>

#include <cstdint>
#include <functional>
#include <string>

// 单个微服务的启动参数：服务名与 service_config.json 中的 name 一致
struct ServiceOptions
{
    std::string name;
    uint16_t default_port = 0;
    std::string default_host = "0.0.0.0";
    std::function<void(grpc::ServerBuilder&)> register_services;
};

// 统一封装日志、配置加载、端口解析、健康检查与优雅退出
class ServiceRunner
{
public:
    // 返回进程退出码：0 正常退出，非 0 启动失败
    static int Run(const ServiceOptions& options, int argc, char** argv);
};
