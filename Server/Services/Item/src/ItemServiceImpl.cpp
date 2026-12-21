#include "ItemServiceImpl.h"
#include "../../../Common/include/Logger.h"

namespace
{
grpc::Status Unimplemented(const std::string& method)
{
    LOG_WARN("{} called but item business logic is not implemented yet", method);
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, method + " is not implemented yet");
}
}

grpc::Status ItemServiceImpl::GetInventory(
    grpc::ServerContext* context,
    const ::ItemService::GetInventoryRequest* request,
    ::ItemService::GetInventoryResponse* response)
{
    LOG_INFO("GetInventory request: steam_id={}", request->steam_id());
    return Unimplemented("ItemService.GetInventory");
}

grpc::Status ItemServiceImpl::GetItemInfo(
    grpc::ServerContext* context,
    const ::ItemService::GetItemInfoRequest* request,
    ::ItemService::GetItemInfoResponse* response)
{
    LOG_INFO("GetItemInfo request: item_id={}", request->item_id());
    return Unimplemented("ItemService.GetItemInfo");
}

grpc::Status ItemServiceImpl::AddItem(
    grpc::ServerContext* context,
    const ::ItemService::AddItemRequest* request,
    ::ItemService::AddItemResponse* response)
{
    LOG_INFO("AddItem request: steam_id={}, item_id={}, count={}",
             request->steam_id(), request->item_id(), request->count());
    return Unimplemented("ItemService.AddItem");
}

grpc::Status ItemServiceImpl::RemoveItem(
    grpc::ServerContext* context,
    const ::ItemService::RemoveItemRequest* request,
    ::ItemService::RemoveItemResponse* response)
{
    LOG_INFO("RemoveItem request: steam_id={}, item_id={}, count={}",
             request->steam_id(), request->item_id(), request->count());
    return Unimplemented("ItemService.RemoveItem");
}

grpc::Status ItemServiceImpl::UseItem(
    grpc::ServerContext* context,
    const ::ItemService::UseItemRequest* request,
    ::ItemService::UseItemResponse* response)
{
    LOG_INFO("UseItem request: steam_id={}, item_id={}, count={}",
             request->steam_id(), request->item_id(), request->count());
    return Unimplemented("ItemService.UseItem");
}
