#include "GrpcItemConsumeClient.h"

#include "ErrorCode.h"
#include "Logger.h"
#include "item.grpc.pb.h"

#include <utility>

GrpcItemConsumeClient::GrpcItemConsumeClient(const std::string& target, std::string caller,
                                             std::string internal_token)
    : channel_(grpc::CreateChannel(target, grpc::InsecureChannelCredentials())),
      caller_(std::move(caller)),
      internal_token_(std::move(internal_token))
{
}

int32_t GrpcItemConsumeClient::Consume(uint64_t steam_id, const std::vector<ConsumeLine>& lines,
                                       int32_t reason, const std::string& idempotency_key,
                                       std::string* error_detail)
{
    auto stub = ::ItemService::ItemService::NewStub(channel_);
    ::ItemService::ConsumeItemsRequest request;
    request.set_steam_id(steam_id);
    request.set_reason(static_cast<::ItemService::ConsumeReason>(reason));
    request.set_idempotency_key(idempotency_key);
    for (const auto& line : lines)
    {
        auto* item = request.add_items();
        item->set_item_id(line.item_id);
        item->set_count(line.count);
    }

    grpc::ClientContext context;
    context.AddMetadata("x-endless-caller", caller_);
    if (!internal_token_.empty())
    {
        context.AddMetadata("x-endless-token", internal_token_);
    }
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(3));

    ::ItemService::ConsumeItemsResponse response;
    const grpc::Status status = stub->ConsumeItems(&context, request, &response);
    if (!status.ok())
    {
        if (error_detail != nullptr)
        {
            *error_detail = status.error_message();
        }
        LOG_ERROR("ConsumeItems rpc failed: steam_id={}, code={}, detail={}", steam_id,
                  static_cast<int>(status.error_code()), status.error_message());
        return ErrorCode::RPC_ERROR;
    }

    if (response.error_code() != 0 && error_detail != nullptr)
    {
        *error_detail = ErrorCode::GetErrorMessage(response.error_code());
    }
    return response.error_code();
}
