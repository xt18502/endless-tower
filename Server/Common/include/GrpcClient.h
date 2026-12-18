#pragma once

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

class GrpcClient
{
public:
    GrpcClient(const std::string& target);
    ~GrpcClient();

    std::shared_ptr<grpc::Channel> GetChannel();
    void Shutdown();

private:
    std::shared_ptr<grpc::Channel> channel_;
    std::string target_;
};
