#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <grpcpp/channel.h>
#include <grpcpp/client_context.h>
#include <grpcpp/support/channel_arguments.h>

// gRPC 通道封装（客户端传输层）：只负责建链、凭据、超时与连接状态，
// 不含任何业务字段，也不依赖 UObject/UE 类型，便于脱离引擎单独编译验证。
class GRPCChannel
{
public:
    enum class EState : int32_t
    {
        Idle,               // 尚未创建或已释放
        Connecting,
        Ready,
        TransientFailure,
        Shutdown
    };

    struct FConfig
    {
        // "host:port"；也接受 gRPC 的 "dns:"/"ipv4:"/"unix:" 方案前缀
        std::string Target;

        // 等待 READY 的上限（仅 WaitForReady 使用，Connect 本身不阻塞）
        std::int32_t ConnectTimeoutMs = 3000;

        // 单次 RPC 的默认 deadline（PrepareRpcContext 使用）
        std::int32_t RequestTimeoutMs = 10000;

        std::int32_t MaxReceiveMessageBytes = 16 * 1024 * 1024;

        // 本地/内网联调用明文；正式环境置 true 并给出根证书
        bool bUseTls = false;
        std::string RootCertPath;   // PEM 根证书，bUseTls 时必填
        std::string ClientCertPath; // mTLS 客户端证书（可选）
        std::string ClientKeyPath;  // mTLS 客户端私钥（可选）

        std::string UserAgentPrefix = "EndlessTowerClient/0.1";
    };

    GRPCChannel() = default;
    ~GRPCChannel();

    GRPCChannel(const GRPCChannel&) = delete;
    GRPCChannel& operator=(const GRPCChannel&) = delete;

    // 创建 channel（不阻塞等待就绪）。失败原因写入 OutError。
    bool Connect(const FConfig& InConfig, std::string& OutError);

    // 释放本对象持有的 channel 引用。由该 channel 派生的 stub 会继续持有底层连接，
    // 因此调用方需要先释放 stub，再调用本函数。
    void Disconnect();

    bool IsConnected() const;  // channel 已创建且未释放
    EState GetState() const;   // gRPC 当前连接状态
    bool WaitForReady(std::int32_t TimeoutMs); // 阻塞直到 READY 或超时

    std::shared_ptr<grpc::Channel> GetChannel() const { return Channel; }
    const FConfig& GetConfig() const { return Config; }
    const std::string& GetTarget() const { return Config.Target; }

    // 给 ClientContext 套上 deadline；TimeoutMs <= 0 时使用 Config.RequestTimeoutMs
    void PrepareRpcContext(grpc::ClientContext& Context, std::int32_t TimeoutMs = 0) const;

    static const char* ToString(EState State);

private:
    FConfig Config;
    std::shared_ptr<grpc::Channel> Channel;
};
