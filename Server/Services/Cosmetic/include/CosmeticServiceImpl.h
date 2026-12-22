#pragma once

#include "cosmetic.grpc.pb.h"

// 8006 CosmeticService 骨架：7 个 RPC 已按 cosmetic.proto 契约注册，
// 业务实现（Steam Inventory / 对账 / 退款）未接入前统一返回 UNIMPLEMENTED，
// 不返回任何“成功”或伪造的目录/库存数据。
class CosmeticServiceImpl final : public ::CosmeticService::CosmeticService::Service
{
public:
    CosmeticServiceImpl() = default;
    ~CosmeticServiceImpl() override = default;

    // ---------- 只读（客户端/8003） ----------
    grpc::Status GetCosmeticCatalog(
        grpc::ServerContext* context,
        const ::CosmeticService::GetCosmeticCatalogRequest* request,
        ::CosmeticService::GetCosmeticCatalogResponse* response) override;

    grpc::Status GetCosmeticInventory(
        grpc::ServerContext* context,
        const ::CosmeticService::GetCosmeticInventoryRequest* request,
        ::CosmeticService::GetCosmeticInventoryResponse* response) override;

    // ---------- 发放/撤销（仅内部服务与 Steam 回调） ----------
    grpc::Status GrantCosmetic(
        grpc::ServerContext* context,
        const ::CosmeticService::GrantCosmeticRequest* request,
        ::CosmeticService::GrantCosmeticResponse* response) override;

    grpc::Status RevokeCosmetic(
        grpc::ServerContext* context,
        const ::CosmeticService::RevokeCosmeticRequest* request,
        ::CosmeticService::RevokeCosmeticResponse* response) override;

    // ---------- 对账（8006 内部任务/运营） ----------
    grpc::Status SyncInventory(
        grpc::ServerContext* context,
        const ::CosmeticService::SyncInventoryRequest* request,
        ::CosmeticService::SyncInventoryResponse* response) override;

    grpc::Status ReconcileMarket(
        grpc::ServerContext* context,
        const ::CosmeticService::ReconcileMarketRequest* request,
        ::CosmeticService::ReconcileMarketResponse* response) override;

    grpc::Status ApplyRefund(
        grpc::ServerContext* context,
        const ::CosmeticService::ApplyRefundRequest* request,
        ::CosmeticService::ApplyRefundResponse* response) override;
};
