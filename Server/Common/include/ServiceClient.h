#pragma once

#include <memory>

#include "GrpcClient.h"
#include <unordered_map>
#include <mutex>

class ServiceClient
{
public:
    static ServiceClient& Instance();

    void Initialize();
    void Shutdown();

    std::shared_ptr<GrpcClient> GetClient(const std::string& service_name);
    void SetServiceAddress(const std::string& service_name, const std::string& address);

private:
    ServiceClient() = default;
    ~ServiceClient() = default;
    ServiceClient(const ServiceClient&) = delete;
    ServiceClient& operator=(const ServiceClient&) = delete;

    std::unordered_map<std::string, std::shared_ptr<GrpcClient>> clients_;
    std::unordered_map<std::string, std::string> addresses_;
    std::mutex mutex_;
};