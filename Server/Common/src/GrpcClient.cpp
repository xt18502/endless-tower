#include "GrpcClient.h"

GrpcClient::GrpcClient(const std::string& target)
    : target_(target)
{
    grpc::ChannelArguments args;
    args.SetMaxReceiveMessageSize(128 * 1024 * 1024);
    args.SetCompressionAlgorithm(GRPC_COMPRESS_GZIP);

    channel_ = grpc::CreateCustomChannel(
        target,
        grpc::SslCredentials(grpc::SslCredentialsOptions()),
        args
    );
}

GrpcClient::~GrpcClient()
{
    Shutdown();
}

std::shared_ptr<grpc::Channel> GrpcClient::GetChannel()
{
    return grpc::CreateCustomChannel(
        target_,
        grpc::SslCredentials(grpc::SslCredentialsOptions()),
        grpc::ChannelArguments()
    );
}

void GrpcClient::Shutdown()
{
    channel_.reset();
}