#pragma once

#include "IItemConsumer.h"

#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

// 通过 gRPC 调用 8004 ConsumeItems，并按内部调用方协议携带 x-endless-caller / x-endless-token。
class GrpcItemConsumeClient final : public IItemConsumer
{
public:
    GrpcItemConsumeClient(const std::string& target, std::string caller, std::string internal_token);

    int32_t Consume(uint64_t steam_id, const std::vector<ConsumeLine>& lines, int32_t reason,
                    const std::string& idempotency_key, std::string* error_detail) override;

private:
    std::shared_ptr<grpc::Channel> channel_;
    std::string caller_;
    std::string internal_token_;
};
