#include "GrpcClient.h"

GrpcClient::GrpcClient(const std::string& target)
    : target_(target)
{
    grpc::ChannelArguments args;
    args.SetMaxReceiveMessageSize(128 * 1024 * 1024);
    args.SetCompressionAlgorithm(GRPC_COMPRESS_GZIP);

    // 服务间走内网明文 gRPC，TLS 只用于网关对外接入
    channel_ = grpc::CreateCustomChannel(
        target,
        grpc::InsecureChannelCredentials(),
        args
    );
}

GrpcClient::~GrpcClient()
{
    Shutdown();
}

std::shared_ptr<grpc::Channel> GrpcClient::GetChannel()
{
    return channel_;
}

void GrpcClient::Shutdown()
{
    channel_.reset();
}
