#include "Network/GRPCChannel.h"

#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>

#include <grpcpp/create_channel.h>
#include <grpcpp/security/credentials.h>

namespace
{
    bool ReadFileToString(const std::string& Path, std::string& OutContent, std::string& OutError)
    {
        std::ifstream Stream(Path, std::ios::binary);
        if (!Stream)
        {
            OutError = "无法读取证书文件：" + Path;
            return false;
        }

        OutContent.assign(std::istreambuf_iterator<char>(Stream), std::istreambuf_iterator<char>());
        if (OutContent.empty())
        {
            OutError = "证书文件内容为空：" + Path;
            return false;
        }
        return true;
    }

    GRPCChannel::EState FromGrpcState(grpc_connectivity_state State)
    {
        switch (State)
        {
        case GRPC_CHANNEL_IDLE:
            return GRPCChannel::EState::Idle;
        case GRPC_CHANNEL_CONNECTING:
            return GRPCChannel::EState::Connecting;
        case GRPC_CHANNEL_READY:
            return GRPCChannel::EState::Ready;
        case GRPC_CHANNEL_TRANSIENT_FAILURE:
            return GRPCChannel::EState::TransientFailure;
        case GRPC_CHANNEL_SHUTDOWN:
            return GRPCChannel::EState::Shutdown;
        }
        return GRPCChannel::EState::TransientFailure;
    }
}

GRPCChannel::~GRPCChannel()
{
    Disconnect();
}

bool GRPCChannel::Connect(const FConfig& InConfig, std::string& OutError)
{
    OutError.clear();

    if (InConfig.Target.empty())
    {
        OutError = "gRPC target 为空（期望 \"host:port\"）";
        return false;
    }

    const bool bHasScheme = InConfig.Target.compare(0, 5, "unix:") == 0
        || InConfig.Target.compare(0, 4, "dns:") == 0
        || InConfig.Target.compare(0, 5, "ipv4:") == 0
        || InConfig.Target.compare(0, 5, "ipv6:") == 0;
    if (!bHasScheme && InConfig.Target.find(':') == std::string::npos)
    {
        OutError = "gRPC target 缺少端口：" + InConfig.Target;
        return false;
    }

    std::shared_ptr<grpc::ChannelCredentials> Credentials;
    if (InConfig.bUseTls)
    {
        if (InConfig.RootCertPath.empty())
        {
            OutError = "TLS 模式需要 RootCertPath（服务端根证书）";
            return false;
        }

        grpc::SslCredentialsOptions SslOptions;
        if (!ReadFileToString(InConfig.RootCertPath, SslOptions.pem_root_certs, OutError))
        {
            return false;
        }
        if (!InConfig.ClientCertPath.empty() && !ReadFileToString(InConfig.ClientCertPath, SslOptions.pem_cert_chain, OutError))
        {
            return false;
        }
        if (!InConfig.ClientKeyPath.empty() && !ReadFileToString(InConfig.ClientKeyPath, SslOptions.pem_private_key, OutError))
        {
            return false;
        }
        Credentials = grpc::SslCredentials(SslOptions);
    }
    else
    {
        Credentials = grpc::InsecureChannelCredentials();
    }

    if (!Credentials)
    {
        OutError = "创建 gRPC 凭据失败";
        return false;
    }

    grpc::ChannelArguments Arguments;
    Arguments.SetMaxReceiveMessageSize(InConfig.MaxReceiveMessageBytes);
    if (!InConfig.UserAgentPrefix.empty())
    {
        Arguments.SetUserAgentPrefix(InConfig.UserAgentPrefix);
    }
    // HTTP/2 keepalive：避免 NAT/负载均衡静默断链后长时间无感知
    Arguments.SetInt(GRPC_ARG_KEEPALIVE_TIME_MS, 30000);
    Arguments.SetInt(GRPC_ARG_KEEPALIVE_TIMEOUT_MS, 10000);
    Arguments.SetInt(GRPC_ARG_KEEPALIVE_PERMIT_WITHOUT_CALLS, 1);

    Config = InConfig;
    Channel = grpc::CreateCustomChannel(Config.Target, Credentials, Arguments);
    if (!Channel)
    {
        OutError = "gRPC channel 创建失败：" + Config.Target;
        return false;
    }

    return true;
}

void GRPCChannel::Disconnect()
{
    Channel.reset();
}

bool GRPCChannel::IsConnected() const
{
    return Channel != nullptr;
}

GRPCChannel::EState GRPCChannel::GetState() const
{
    if (!Channel)
    {
        return EState::Idle;
    }
    // try_to_connect = false：只查询状态，不额外发起连接
    return FromGrpcState(Channel->GetState(false));
}

bool GRPCChannel::WaitForReady(std::int32_t TimeoutMs)
{
    if (!Channel)
    {
        return false;
    }

    const std::int32_t EffectiveTimeout = TimeoutMs > 0 ? TimeoutMs : Config.ConnectTimeoutMs;
    const auto Deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(EffectiveTimeout);

    while (true)
    {
        // try_to_connect = true：驱动 channel 进入连接流程
        if (Channel->GetState(true) == GRPC_CHANNEL_READY)
        {
            return true;
        }
        if (std::chrono::steady_clock::now() >= Deadline)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

void GRPCChannel::PrepareRpcContext(grpc::ClientContext& Context, std::int32_t TimeoutMs) const
{
    const std::int32_t EffectiveTimeout = TimeoutMs > 0 ? TimeoutMs : Config.RequestTimeoutMs;
    if (EffectiveTimeout > 0)
    {
        Context.set_deadline(std::chrono::system_clock::now() + std::chrono::milliseconds(EffectiveTimeout));
    }
}

const char* GRPCChannel::ToString(EState State)
{
    switch (State)
    {
    case EState::Idle:
        return "Idle";
    case EState::Connecting:
        return "Connecting";
    case EState::Ready:
        return "Ready";
    case EState::TransientFailure:
        return "TransientFailure";
    case EState::Shutdown:
        return "Shutdown";
    }
    return "Unknown";
}
