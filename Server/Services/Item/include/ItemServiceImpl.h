#pragma once

#include "item.grpc.pb.h"

// V2：8004 进程的 gRPC 服务骨架。
// 本阶段只保证服务可注册、可监听，道具业务逻辑（背包/掉落/堆叠）统一返回 UNIMPLEMENTED。
class ItemServiceImpl final : public ::ItemService::ItemService::Service
{
public:
    ItemServiceImpl() = default;
    ~ItemServiceImpl() override = default;

    grpc::Status GetInventory(
        grpc::ServerContext* context,
        const ::ItemService::GetInventoryRequest* request,
        ::ItemService::GetInventoryResponse* response) override;

    grpc::Status GetItemInfo(
        grpc::ServerContext* context,
        const ::ItemService::GetItemInfoRequest* request,
        ::ItemService::GetItemInfoResponse* response) override;

    grpc::Status AddItem(
        grpc::ServerContext* context,
        const ::ItemService::AddItemRequest* request,
        ::ItemService::AddItemResponse* response) override;

    grpc::Status RemoveItem(
        grpc::ServerContext* context,
        const ::ItemService::RemoveItemRequest* request,
        ::ItemService::RemoveItemResponse* response) override;

    grpc::Status UseItem(
        grpc::ServerContext* context,
        const ::ItemService::UseItemRequest* request,
        ::ItemService::UseItemResponse* response) override;
};
