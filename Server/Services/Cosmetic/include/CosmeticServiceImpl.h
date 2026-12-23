#pragma once

#include "CosmeticCatalog.h"
#include "CosmeticCallGuard.h"
#include "ICosmeticRepository.h"
#include "ISteamInventoryGateway.h"

#include "cosmetic.grpc.pb.h"

#include <memory>
#include <string>

// 8006 CosmeticService：外观目录 + 本地库存镜像 + Steam 发放/撤销/对账/退款。
// - 目录来自 Config/cosmetic_catalog.json；
// - 库存/发放/撤销落 MySQL（无库降级为内存实现）；
// - 依赖 Steam Inventory 的对账类 RPC 在未接入 SDK 时返回 SERVICE_UNAVAILABLE，不伪造结果。
class CosmeticServiceImpl final : public ::CosmeticService::CosmeticService::Service
{
public:
    CosmeticServiceImpl(std::shared_ptr<ICosmeticRepository> repository,
                        std::shared_ptr<const CosmeticCatalog> catalog,
                        std::shared_ptr<ISteamInventoryGateway> steam_gateway,
                        std::string internal_token);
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

private:
    bool RejectIfNotAllowed(grpc::ServerContext* context, const char* method,
                            grpc::Status* status) const;

    // 撤销/退款前统一走 Steam 撤物：失败返回 SERVICE_UNAVAILABLE，调用方不得落状态
    int32_t RemoveSteamItemFor(uint64_t steam_id, const CosmeticInventoryRecord& record,
                               const char* rpc_name);

    // 同步单个玩家；返回业务错误码（0 = 成功）
    int32_t SyncPlayer(uint64_t steam_id, ::CosmeticService::SyncInventoryResponse* response);
    // 批量模式：按本地已知玩家取批次
    int32_t SyncBatch(uint32_t batch_size, ::CosmeticService::SyncInventoryResponse* response);

    static void FillInventory(const CosmeticInventoryRecord& record,
                              ::CosmeticService::CosmeticItem* target);

    std::shared_ptr<ICosmeticRepository> repository_;
    std::shared_ptr<const CosmeticCatalog> catalog_;
    std::shared_ptr<ISteamInventoryGateway> steam_gateway_;
    CosmeticCallGuard guard_;
};
