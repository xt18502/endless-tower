#pragma once

#include <grpcpp/grpcpp.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// 单个服务进程的运行时配置，来源于 Config/service_config.json 的 services 数组
struct ServiceRuntimeConfig
{
    std::string name;
    std::string host = "127.0.0.1";
    uint16_t port = 0;
    // 该进程对外提供的 gRPC 服务名（V2 起 8002 同时提供 SkillSystemService 与 SkillResonanceService）
    std::vector<std::string> grpc_services;
};

// 8 个微服务共用的启动骨架：加载配置 -> 初始化日志/数据层 -> 注册 gRPC 服务 -> 监听 -> 优雅退出
class ServiceRunner
{
public:
    explicit ServiceRunner(std::string service_name, std::string config_path = "");
    ~ServiceRunner();

    ServiceRunner(const ServiceRunner&) = delete;
    ServiceRunner& operator=(const ServiceRunner&) = delete;

    // 加载配置、初始化日志与数据层；配置缺失或日志不可用时返回 false
    bool Initialize();

    void RegisterService(grpc::Service* service);

    // 阻塞运行，收到 SIGTERM/SIGINT 后优雅关闭；返回进程退出码
    int Run();

    const ServiceRuntimeConfig& Config() const { return config_; }
    uint16_t Port() const { return config_.port; }

    // 内部服务调用令牌（security.internal_token，支持 ${ENV} 注入）
    std::string InternalToken() const;

private:
    bool LoadServiceConfig();
    void InitializeLogger();
    void InitializeDataLayer();

    std::string service_name_;
    std::string config_path_;
    ServiceRuntimeConfig config_;
    std::vector<grpc::Service*> services_;
    std::unique_ptr<grpc::Server> server_;
    bool initialized_ = false;
};
