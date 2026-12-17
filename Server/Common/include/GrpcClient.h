#pragma once

#include <grpc++/grpc++.h>
#include <memory>
#include <string>
#include <functional>

class GrpcClient
{
public:
    GrpcClient(const std::string& target);
    ~GrpcClient();

    std::unique_ptr<grpc::Channel> GetChannel();
    void Shutdown();

private:
    std::unique_ptr<grpc::Channel> channel_;
    std::string target_;
};

using GrpcCallback = std::function<void(const grpc::Status& status, const std::string& response)>;