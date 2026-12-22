#include "CosmeticServiceImpl.h"
#include "../../../Common/include/Logger.h"

namespace
{
// 骨架阶段统一出口：未接入 Steam Inventory / 本地镜像表前，任何 RPC 都不得返回成功语义
grpc::Status Unimplemented(const char* rpc_name)
{
    const std::string message =
        std::string("CosmeticService.") + rpc_name + " is not implemented yet";
    LOG_WARN("{}", message);
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, message);
}
}

grpc::Status CosmeticServiceImpl::GetCosmeticCatalog(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::GetCosmeticCatalogRequest* request,
    ::CosmeticService::GetCosmeticCatalogResponse* /*response*/)
{
    LOG_INFO("GetCosmeticCatalog request: content_version={}", request->content_version());
    return Unimplemented("GetCosmeticCatalog");
}

grpc::Status CosmeticServiceImpl::GetCosmeticInventory(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::GetCosmeticInventoryRequest* request,
    ::CosmeticService::GetCosmeticInventoryResponse* /*response*/)
{
    LOG_INFO("GetCosmeticInventory request: steam_id={}, offset={}, limit={}",
             request->steam_id(), request->offset(), request->limit());
    return Unimplemented("GetCosmeticInventory");
}

grpc::Status CosmeticServiceImpl::GrantCosmetic(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::GrantCosmeticRequest* request,
    ::CosmeticService::GrantCosmeticResponse* /*response*/)
{
    LOG_INFO("GrantCosmetic request: steam_id={}, cosmetic_id={}, idempotency_key={}",
             request->steam_id(), request->cosmetic_id(), request->idempotency_key());
    return Unimplemented("GrantCosmetic");
}

grpc::Status CosmeticServiceImpl::RevokeCosmetic(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::RevokeCosmeticRequest* request,
    ::CosmeticService::RevokeCosmeticResponse* /*response*/)
{
    LOG_INFO("RevokeCosmetic request: steam_id={}, grant_id={}, idempotency_key={}",
             request->steam_id(), request->grant_id(), request->idempotency_key());
    return Unimplemented("RevokeCosmetic");
}

grpc::Status CosmeticServiceImpl::SyncInventory(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::SyncInventoryRequest* request,
    ::CosmeticService::SyncInventoryResponse* /*response*/)
{
    LOG_INFO("SyncInventory request: steam_id={}, batch_size={}",
             request->steam_id(), request->batch_size());
    return Unimplemented("SyncInventory");
}

grpc::Status CosmeticServiceImpl::ReconcileMarket(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::ReconcileMarketRequest* request,
    ::CosmeticService::ReconcileMarketResponse* /*response*/)
{
    LOG_INFO("ReconcileMarket request: steam_id={}, window=[{}, {})",
             request->steam_id(), request->window_start(), request->window_end());
    return Unimplemented("ReconcileMarket");
}

grpc::Status CosmeticServiceImpl::ApplyRefund(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::ApplyRefundRequest* request,
    ::CosmeticService::ApplyRefundResponse* /*response*/)
{
    LOG_INFO("ApplyRefund request: steam_id={}, external_ref={}, idempotency_key={}",
             request->steam_id(), request->external_ref(), request->idempotency_key());
    return Unimplemented("ApplyRefund");
}
