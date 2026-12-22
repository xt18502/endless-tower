#include "ItemServiceImpl.h"

#include "ItemCatalog.h"
#include "ItemSigner.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <unordered_set>

namespace
{
constexpr uint32_t kMaxDropsPerCommit = 50;
constexpr uint32_t kMaxGrantItems = 20;
constexpr uint32_t kMaxLedgerLimit = 200;
constexpr uint32_t kDefaultPageSize = 100;
constexpr size_t kMaxIdLength = 96;

bool ValidateId(const std::string& value, size_t max_length = kMaxIdLength)
{
    return !value.empty() && value.size() <= max_length;
}

uint32_t NormalizeLimit(uint32_t limit, uint32_t default_value, uint32_t max_value)
{
    if (limit == 0)
    {
        return default_value;
    }
    return limit > max_value ? max_value : limit;
}
}

ItemServiceImpl::ItemServiceImpl(std::shared_ptr<IItemRepository> repository, std::string internal_token)
    : repository_(std::move(repository)), guard_(std::move(internal_token))
{
}

bool ItemServiceImpl::RejectIfNotInternal(grpc::ServerContext* context, const char* method,
                                          grpc::Status* status) const
{
    if (guard_.IsInternalCall(context))
    {
        return false;
    }

    LOG_WARN("{} rejected: caller='{}' (CALLER_NOT_ALLOWED)", method, guard_.CallerName(context));
    *status = grpc::Status(grpc::StatusCode::PERMISSION_DENIED, ItemCallGuard::kRejectedReason);
    return true;
}

void ItemServiceImpl::FillInstance(const ItemInstanceRecord& record,
                                   ::ItemService::ItemInstance* target)
{
    target->set_instance_id(record.instance_id);
    target->set_item_id(record.item_id);
    target->set_count(record.count);
    target->set_bound(record.bound);
    target->set_slot_index(record.slot_index);
    target->set_version(record.version);
    target->set_acquired_at(record.acquired_at);
    target->set_source(record.source);
    target->set_run_id(record.run_id);
    target->set_drop_uid(record.drop_uid);
}

grpc::Status ItemServiceImpl::GetInventory(grpc::ServerContext* context,
                                           const ::ItemService::GetInventoryRequest* request,
                                           ::ItemService::GetInventoryResponse* response)
{
    (void)context;
    if (request->steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const auto items = repository_->GetInventory(request->steam_id());
    const uint32_t offset = request->offset();
    const uint32_t limit = NormalizeLimit(request->limit(), kDefaultPageSize, kMaxLedgerLimit);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_total(static_cast<uint32_t>(items.size()));
    response->set_used_slots(static_cast<uint32_t>(items.size()));
    response->set_capacity(ITEM_INVENTORY_CAPACITY);

    for (uint32_t index = offset; index < items.size() && index < offset + limit; ++index)
    {
        FillInstance(items[index], response->add_items());
    }

    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetItemInfo(grpc::ServerContext* context,
                                          const ::ItemService::GetItemInfoRequest* request,
                                          ::ItemService::GetItemInfoResponse* response)
{
    (void)context;
    ItemDefinition definition;
    if (!ItemCatalog::Find(request->item_id(), definition))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_item_id(definition.item_id);
    response->set_name(definition.name);
    response->set_rarity(definition.rarity);
    response->set_item_type(definition.item_type);
    response->set_max_stack(definition.max_stack);
    response->set_tradeable(definition.tradeable);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetItemInstance(grpc::ServerContext* context,
                                              const ::ItemService::GetItemInstanceRequest* request,
                                              ::ItemService::GetItemInstanceResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || !ValidateId(request->instance_id()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const auto instance = repository_->GetInstance(request->steam_id(), request->instance_id());
    if (!instance)
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    FillInstance(*instance, response->mutable_item());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetLoadout(grpc::ServerContext* context,
                                         const ::ItemService::GetLoadoutRequest* request,
                                         ::ItemService::GetLoadoutResponse* response)
{
    (void)context;
    if (request->steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const auto equipped = repository_->GetLoadout(request->steam_id());
    response->set_error_code(ErrorCode::SUCCESS);
    for (const auto& instance : equipped)
    {
        auto* slot = response->add_slots();
        slot->set_slot_index(static_cast<uint32_t>(instance.slot_index));
        slot->set_instance_id(instance.instance_id);
        slot->set_item_id(instance.item_id);
        slot->set_version(instance.version);
    }
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetLootSnapshot(grpc::ServerContext* context,
                                               const ::ItemService::GetLootSnapshotRequest* request,
                                               ::ItemService::GetLootSnapshotResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || !ValidateId(request->run_id()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const auto snapshot = repository_->GetRunSnapshot(request->run_id());
    if (!snapshot || snapshot->steam_id != request->steam_id())
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        response->set_run_id(request->run_id());
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_run_id(snapshot->run_id);
    response->set_snapshot_sha(snapshot->snapshot_sha);
    response->set_result_sig(snapshot->result_sig);
    response->set_committed(snapshot->committed);
    response->set_rolled_back(snapshot->rolled_back);
    response->set_committed_at(snapshot->committed_at);

    for (const auto& drop : snapshot->drops)
    {
        auto* target = response->add_drops();
        target->set_drop_uid(drop.drop_uid);
        target->set_item_id(drop.item_id);
        target->set_count(drop.count);
        target->set_bound(drop.bound);
    }
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetItemLedger(grpc::ServerContext* context,
                                             const ::ItemService::GetItemLedgerRequest* request,
                                             ::ItemService::GetItemLedgerResponse* response)
{
    (void)context;
    if (request->steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const uint32_t limit = NormalizeLimit(request->limit(), kDefaultPageSize, kMaxLedgerLimit);
    const auto page = repository_->GetLedger(request->steam_id(), request->offset(), limit);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_total(static_cast<uint32_t>(page.total));
    for (const auto& entry : page.entries)
    {
        auto* target = response->add_entries();
        target->set_ledger_id(entry.ledger_id);
        target->set_instance_id(entry.instance_id);
        target->set_item_id(entry.item_id);
        target->set_delta(entry.delta);
        target->set_reason(entry.reason);
        target->set_run_id(entry.run_id);
        target->set_drop_uid(entry.drop_uid);
        target->set_idempotency_key(entry.idempotency_key);
        target->set_version(entry.version);
        target->set_created_at(entry.created_at);
    }
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::EquipItem(grpc::ServerContext* context,
                                        const ::ItemService::EquipItemRequest* request,
                                        ::ItemService::EquipItemResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "EquipItem", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || !ValidateId(request->instance_id()) ||
        request->slot_index() >= ITEM_EQUIP_SLOT_COUNT)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    EquipRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.instance_id = request->instance_id();
    repo_request.slot_index = request->slot_index();
    repo_request.expected_version = request->expected_version();

    const EquipResult result = repository_->Equip(repo_request);
    response->set_error_code(result.error_code);
    if (result.error_code == ErrorCode::SUCCESS)
    {
        FillInstance(result.instance, response->mutable_item());
        LOG_INFO("EquipItem: steam_id={}, instance={}, slot={}, version={}", request->steam_id(),
                 result.instance.instance_id, result.instance.slot_index, result.instance.version);
    }
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::UnequipItem(grpc::ServerContext* context,
                                          const ::ItemService::UnequipItemRequest* request,
                                          ::ItemService::UnequipItemResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "UnequipItem", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || !ValidateId(request->instance_id()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    EquipRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.instance_id = request->instance_id();
    repo_request.expected_version = request->expected_version();

    const EquipResult result = repository_->Unequip(repo_request);
    response->set_error_code(result.error_code);
    if (result.error_code == ErrorCode::SUCCESS)
    {
        FillInstance(result.instance, response->mutable_item());
    }
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::CommitRunDrops(grpc::ServerContext* context,
                                              const ::ItemService::CommitRunDropsRequest* request,
                                              ::ItemService::CommitRunDropsResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "CommitRunDrops", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || !ValidateId(request->run_id()) ||
        !ValidateId(request->idempotency_key()) || request->snapshot_sha().empty() ||
        request->drops().empty() || request->drops_size() > kMaxDropsPerCommit)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    std::vector<RunDropInput> drops;
    std::unordered_set<std::string> seen_drops;
    for (const auto& drop : request->drops())
    {
        if (!ValidateId(drop.drop_uid()) || drop.item_id() == 0 || drop.count() == 0)
        {
            response->set_error_code(ErrorCode::INVALID_PARAMETER);
            return grpc::Status::OK;
        }
        if (!seen_drops.insert(drop.drop_uid()).second)
        {
            response->set_error_code(ErrorCode::DUPLICATE_DROP);
            return grpc::Status::OK;
        }

        RunDropInput input;
        input.drop_uid = drop.drop_uid();
        input.item_id = drop.item_id();
        input.count = drop.count();
        input.bound = drop.bound();
        drops.push_back(input);
    }

    // 硬门槛：snapshot_sha 必须与服务端按同一规范化规则重算的结果一致
    const std::string expected_sha =
        ItemSigner::ComputeSnapshotSha(request->steam_id(), request->run_id(), drops);
    if (expected_sha != request->snapshot_sha())
    {
        LOG_WARN("CommitRunDrops snapshot mismatch: run={}, steam_id={}, expected={}, got={}",
                 request->run_id(), request->steam_id(), expected_sha, request->snapshot_sha());
        response->set_error_code(ErrorCode::SNAPSHOT_MISMATCH);
        response->set_run_id(request->run_id());
        return grpc::Status::OK;
    }

    CommitRunRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.run_id = request->run_id();
    repo_request.snapshot_sha = request->snapshot_sha();
    repo_request.idempotency_key = request->idempotency_key();
    repo_request.drops = drops;
    repo_request.floor_number = request->floor_number();

    const CommitRunResult result = repository_->CommitRun(repo_request);

    response->set_error_code(result.error_code);
    response->set_run_id(result.run_id);
    response->set_snapshot_sha(result.snapshot_sha);
    response->set_result_sig(result.result_sig);
    response->set_total_item_count(result.total_item_count);
    response->set_replayed(result.replayed);
    for (const auto& instance_id : result.granted_instance_ids)
    {
        response->add_granted_instance_ids(instance_id);
    }

    LOG_INFO("CommitRunDrops: run={}, steam_id={}, drops={}, items={}, error={}, replayed={}",
             request->run_id(), request->steam_id(), request->drops_size(),
             result.total_item_count, result.error_code, result.replayed);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::RollbackRunDrops(grpc::ServerContext* context,
                                                const ::ItemService::RollbackRunDropsRequest* request,
                                                ::ItemService::RollbackRunDropsResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "RollbackRunDrops", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || !ValidateId(request->run_id()) ||
        !ValidateId(request->idempotency_key()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    RollbackRunRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.run_id = request->run_id();
    repo_request.reason = request->reason();
    repo_request.idempotency_key = request->idempotency_key();

    const RollbackRunResult result = repository_->RollbackRun(repo_request);

    response->set_error_code(result.error_code);
    response->set_run_id(result.run_id);
    response->set_removed_instance_count(result.removed_instance_count);
    response->set_removed_item_count(result.removed_item_count);
    response->set_replayed(result.replayed);

    LOG_INFO("RollbackRunDrops: run={}, steam_id={}, removed_instances={}, removed_items={}, error={}",
             request->run_id(), request->steam_id(), result.removed_instance_count,
             result.removed_item_count, result.error_code);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GrantByMail(grpc::ServerContext* context,
                                          const ::ItemService::GrantByMailRequest* request,
                                          ::ItemService::GrantByMailResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "GrantByMail", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || !ValidateId(request->mail_id()) ||
        !ValidateId(request->idempotency_key()) || request->items().empty() ||
        request->items_size() > kMaxGrantItems)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    GrantRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.idempotency_key = request->idempotency_key();
    repo_request.source = "mail";
    repo_request.reference_id = request->mail_id();

    for (const auto& item : request->items())
    {
        if (item.item_id() == 0 || item.count() == 0)
        {
            response->set_error_code(ErrorCode::INVALID_PARAMETER);
            return grpc::Status::OK;
        }
        RunDropInput input;
        input.item_id = item.item_id();
        input.count = item.count();
        input.bound = item.bound();
        repo_request.items.push_back(input);
    }

    const GrantResult result = repository_->GrantByMail(repo_request);
    response->set_error_code(result.error_code);
    response->set_total_item_count(result.total_item_count);
    response->set_replayed(result.replayed);
    for (const auto& instance_id : result.granted_instance_ids)
    {
        response->add_granted_instance_ids(instance_id);
    }

    LOG_INFO("GrantByMail: mail={}, steam_id={}, items={}, error={}, replayed={}",
             request->mail_id(), request->steam_id(), result.total_item_count, result.error_code,
             result.replayed);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::AdminGrantItem(grpc::ServerContext* context,
                                              const ::ItemService::AdminGrantItemRequest* request,
                                              ::ItemService::AdminGrantItemResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "AdminGrantItem", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || request->item_id() == 0 || request->count() == 0 ||
        !ValidateId(request->idempotency_key()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    GrantRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.idempotency_key = request->idempotency_key();
    repo_request.source = "admin_grant";
    repo_request.reference_id = request->idempotency_key();

    RunDropInput input;
    input.item_id = request->item_id();
    input.count = request->count();
    input.bound = request->bound();
    repo_request.items.push_back(input);

    const GrantResult result = repository_->AdminGrant(repo_request);
    response->set_error_code(result.error_code);
    response->set_replayed(result.replayed);
    if (result.error_code == ErrorCode::SUCCESS && !result.granted_instance_ids.empty())
    {
        response->set_instance_id(result.granted_instance_ids.front());
    }

    LOG_INFO("AdminGrantItem: steam_id={}, item={}, count={}, error={}", request->steam_id(),
             request->item_id(), request->count(), result.error_code);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::AdminRemoveItem(grpc::ServerContext* context,
                                               const ::ItemService::AdminRemoveItemRequest* request,
                                               ::ItemService::AdminRemoveItemResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "AdminRemoveItem", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || !ValidateId(request->instance_id()) ||
        !ValidateId(request->idempotency_key()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    AdminRemoveRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.instance_id = request->instance_id();
    repo_request.expected_version = request->expected_version();
    repo_request.reason = request->reason();
    repo_request.idempotency_key = request->idempotency_key();

    const AdminRemoveResult result = repository_->AdminRemove(repo_request);
    response->set_error_code(result.error_code);
    response->set_removed(result.removed);
    response->set_replayed(result.replayed);

    LOG_INFO("AdminRemoveItem: steam_id={}, instance={}, removed={}, error={}", request->steam_id(),
             request->instance_id(), result.removed, result.error_code);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::UseItem(grpc::ServerContext* context,
                                      const ::ItemService::UseItemRequest* request,
                                      ::ItemService::UseItemResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // P1 后置：使用道具涉及消耗与效果结算，本阶段不开放
    LOG_WARN("UseItem is deferred to P1");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "ItemService.UseItem is deferred to P1");
}

grpc::Status ItemServiceImpl::ConsumeItems(
    grpc::ServerContext* context,
    const ::ItemService::ConsumeItemsRequest* request,
    ::ItemService::ConsumeItemsResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 消耗道具（P0 第 17 个）)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("ItemService.ConsumeItems is registered but not implemented yet (V2 消耗道具（P0 第 17 个）)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: ItemService.ConsumeItems");
}

grpc::Status ItemServiceImpl::GetMailbox(
    grpc::ServerContext* context,
    const ::ItemService::GetMailboxRequest* request,
    ::ItemService::GetMailboxResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 邮件列表)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("ItemService.GetMailbox is registered but not implemented yet (V2 邮件列表)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: ItemService.GetMailbox");
}

grpc::Status ItemServiceImpl::ClaimMail(
    grpc::ServerContext* context,
    const ::ItemService::ClaimMailRequest* request,
    ::ItemService::ClaimMailResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 邮件领取)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("ItemService.ClaimMail is registered but not implemented yet (V2 邮件领取)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: ItemService.ClaimMail");
}

grpc::Status ItemServiceImpl::RevokeMail(
    grpc::ServerContext* context,
    const ::ItemService::RevokeMailRequest* request,
    ::ItemService::RevokeMailResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 邮件撤回)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("ItemService.RevokeMail is registered but not implemented yet (V2 邮件撤回)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: ItemService.RevokeMail");
}

grpc::Status ItemServiceImpl::GetTowerGateStatus(
    grpc::ServerContext* context,
    const ::ItemService::GetTowerGateStatusRequest* request,
    ::ItemService::GetTowerGateStatusResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 塔门状态)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("ItemService.GetTowerGateStatus is registered but not implemented yet (V2 塔门状态)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: ItemService.GetTowerGateStatus");
}

grpc::Status ItemServiceImpl::UnlockTowerGate(
    grpc::ServerContext* context,
    const ::ItemService::UnlockTowerGateRequest* request,
    ::ItemService::UnlockTowerGateResponse* response)
{
    (void)context;
    (void)request;
    (void)response;
    // TODO(V2 塔门解锁)：V2 契约已冻结，业务逻辑待实现
    LOG_WARN("ItemService.UnlockTowerGate is registered but not implemented yet (V2 塔门解锁)");
    return grpc::Status(grpc::StatusCode::UNIMPLEMENTED, "TODO: ItemService.UnlockTowerGate");
}
