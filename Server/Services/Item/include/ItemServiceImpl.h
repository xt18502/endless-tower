#pragma once

#include "item.grpc.pb.h"

#include "IItemRepository.h"
#include "ItemCallGuard.h"
#include "TowerGateCatalog.h"

#include <memory>
#include <string>

// V2 冻结契约实现：
// - 读接口无调用方限制；
// - 写接口要求内部服务调用，否则返回 CALLER_NOT_ALLOWED；
// - 掉落结算以 snapshot_sha 校验 + drop_uid 唯一 + idempotency_key 重放保证幂等。
class ItemServiceImpl final : public ::ItemService::ItemService::Service
{
public:
    ItemServiceImpl(std::shared_ptr<IItemRepository> repository, std::string internal_token,
                    std::shared_ptr<const TowerGateCatalog> gate_catalog);
    ~ItemServiceImpl() override = default;

    grpc::Status GetInventory(grpc::ServerContext* context,
                              const ::ItemService::GetInventoryRequest* request,
                              ::ItemService::GetInventoryResponse* response) override;

    grpc::Status GetItemInfo(grpc::ServerContext* context,
                             const ::ItemService::GetItemInfoRequest* request,
                             ::ItemService::GetItemInfoResponse* response) override;

    grpc::Status GetItemInstance(grpc::ServerContext* context,
                                 const ::ItemService::GetItemInstanceRequest* request,
                                 ::ItemService::GetItemInstanceResponse* response) override;

    grpc::Status GetLoadout(grpc::ServerContext* context,
                            const ::ItemService::GetLoadoutRequest* request,
                            ::ItemService::GetLoadoutResponse* response) override;

    grpc::Status GetLootSnapshot(grpc::ServerContext* context,
                                 const ::ItemService::GetLootSnapshotRequest* request,
                                 ::ItemService::GetLootSnapshotResponse* response) override;

    grpc::Status GetItemLedger(grpc::ServerContext* context,
                               const ::ItemService::GetItemLedgerRequest* request,
                               ::ItemService::GetItemLedgerResponse* response) override;

    grpc::Status EquipItem(grpc::ServerContext* context,
                           const ::ItemService::EquipItemRequest* request,
                           ::ItemService::EquipItemResponse* response) override;

    grpc::Status UnequipItem(grpc::ServerContext* context,
                             const ::ItemService::UnequipItemRequest* request,
                             ::ItemService::UnequipItemResponse* response) override;

    grpc::Status CommitRunDrops(grpc::ServerContext* context,
                                const ::ItemService::CommitRunDropsRequest* request,
                                ::ItemService::CommitRunDropsResponse* response) override;

    grpc::Status RollbackRunDrops(grpc::ServerContext* context,
                                  const ::ItemService::RollbackRunDropsRequest* request,
                                  ::ItemService::RollbackRunDropsResponse* response) override;

    grpc::Status GrantByMail(grpc::ServerContext* context,
                             const ::ItemService::GrantByMailRequest* request,
                             ::ItemService::GrantByMailResponse* response) override;

    grpc::Status AdminGrantItem(grpc::ServerContext* context,
                                const ::ItemService::AdminGrantItemRequest* request,
                                ::ItemService::AdminGrantItemResponse* response) override;

    grpc::Status AdminRemoveItem(grpc::ServerContext* context,
                                 const ::ItemService::AdminRemoveItemRequest* request,
                                 ::ItemService::AdminRemoveItemResponse* response) override;

    grpc::Status UseItem(grpc::ServerContext* context,
                         const ::ItemService::UseItemRequest* request,
                         ::ItemService::UseItemResponse* response) override;

private:
    bool RejectIfNotInternal(grpc::ServerContext* context, const char* method,
                             grpc::Status* status) const;

    static void FillInstance(const ItemInstanceRecord& record, ::ItemService::ItemInstance* target);

    std::shared_ptr<IItemRepository> repository_;
    ItemCallGuard guard_;
    // tower_id -> gate_id 映射：塔门解锁按 tower_id 查门并校验归属，不信任客户端自带的门号
    std::shared_ptr<const TowerGateCatalog> gate_catalog_;

    grpc::Status ConsumeItems(
        grpc::ServerContext* context,
        const ::ItemService::ConsumeItemsRequest* request,
        ::ItemService::ConsumeItemsResponse* response) override;

    grpc::Status GetMailbox(
        grpc::ServerContext* context,
        const ::ItemService::GetMailboxRequest* request,
        ::ItemService::GetMailboxResponse* response) override;

    grpc::Status ClaimMail(
        grpc::ServerContext* context,
        const ::ItemService::ClaimMailRequest* request,
        ::ItemService::ClaimMailResponse* response) override;

    grpc::Status RevokeMail(
        grpc::ServerContext* context,
        const ::ItemService::RevokeMailRequest* request,
        ::ItemService::RevokeMailResponse* response) override;

    grpc::Status GetTowerGateStatus(
        grpc::ServerContext* context,
        const ::ItemService::GetTowerGateStatusRequest* request,
        ::ItemService::GetTowerGateStatusResponse* response) override;

    grpc::Status UnlockTowerGate(
        grpc::ServerContext* context,
        const ::ItemService::UnlockTowerGateRequest* request,
        ::ItemService::UnlockTowerGateResponse* response) override;
};
