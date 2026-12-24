#include "ItemServiceImpl.h"

#include "ItemCatalog.h"
#include "ItemSigner.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <algorithm>
#include <unordered_map>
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

ItemServiceImpl::ItemServiceImpl(std::shared_ptr<IItemRepository> repository,
                                 std::string internal_token,
                                 std::shared_ptr<const TowerGateCatalog> gate_catalog)
    : repository_(std::move(repository)),
      guard_(std::move(internal_token)),
      gate_catalog_(std::move(gate_catalog))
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
        // 材料类道具投递到独立材料容器，其余进仓库
        ItemDefinition definition;
        ItemCatalog::Find(item.item_id(), definition);
        input.container = (definition.item_type == 3 || definition.item_type == 7)
                              ? ITEM_CONTAINER_MATERIAL
                              : ITEM_CONTAINER_WAREHOUSE;
        repo_request.items.push_back(input);
    }

    const GrantResult result = repository_->GrantByMail(repo_request);
    response->set_error_code(result.error_code);
    response->set_total_item_count(result.total_item_count);
    response->set_replayed(result.replayed);
    // GrantByMail 改为建邮件：不再直接发放实例，granted_instance_ids 恒为空
    response->set_mail_id(result.mail_id);
    response->set_attachment_count(result.attachment_count);

    LOG_INFO("GrantByMail: mail={}, steam_id={}, attachments={}, items={}, error={}, replayed={}",
             request->mail_id(), request->steam_id(), result.attachment_count, result.total_item_count,
             result.error_code, result.replayed);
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
    grpc::Status denied;
    if (RejectIfNotInternal(context, "UseItem", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || request->instance_id().empty() || request->count() == 0 ||
        !ValidateId(request->idempotency_key()))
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

    // 只有消耗品可使用；装备/材料/货币等一律拒绝
    ItemDefinition definition;
    ItemCatalog::Find(instance->item_id, definition);
    if (definition.item_type != ::ItemService::ITEM_TYPE_CONSUMABLE)
    {
        LOG_WARN("UseItem rejected: steam_id={}, instance={}, item_id={}, item_type={} (ITEM_NOT_USABLE)",
                 request->steam_id(), request->instance_id(), instance->item_id, definition.item_type);
        response->set_error_code(ErrorCode::ITEM_NOT_USABLE);
        return grpc::Status::OK;
    }

    ConsumeRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.reason = CONSUME_REASON_USE_ITEM;
    repo_request.idempotency_key = request->idempotency_key();
    repo_request.items.push_back(
        ConsumeItemInput{request->instance_id(), instance->item_id, request->count()});

    const ConsumeResult result = repository_->Consume(repo_request);
    response->set_error_code(result.error_code);

    // TODO(消耗品效果)：buff/恢复等效果结算待战斗侧接入，当前只做扣除与流水
    LOG_INFO("UseItem: steam_id={}, instance={}, item_id={}, count={}, error={}, replayed={}",
             request->steam_id(), request->instance_id(), instance->item_id, request->count(),
             result.error_code, result.replayed);
    return grpc::Status::OK;
}

namespace
{
void FillMailSummary(const MailRecord& mail, ::ItemService::MailSummary* target)
{
    target->set_mail_id(mail.mail_id);
    target->set_sender(mail.sender);
    target->set_title(mail.title);
    target->set_mail_type(mail.mail_type);
    target->set_created_at(mail.created_at);
    target->set_expires_at(mail.expires_at);
    target->set_claimed(mail.claimed);
    target->set_revoked(mail.revoked);
    target->set_attachment_count(static_cast<uint32_t>(mail.attachments.size()));
}

void FillGate(const GateRecord& gate, ::ItemService::TowerGateStatus* target)
{
    target->set_tower_id(gate.tower_id);
    target->set_gate_id(gate.gate_id);
    target->set_required_fragments(gate.required_fragments);
    target->set_current_fragments(gate.current_fragments);
    target->set_unlocked(gate.unlocked);
    target->set_unlocked_at(gate.unlocked_at);
}

// ConsumeItems：reason 与调用方强绑定（突破只允许 8001、变体解锁只允许 8002、其他走白名单）
bool ConsumeCallerAllowed(int32_t reason, const std::string& caller)
{
    switch (reason)
    {
        case CONSUME_REASON_BREAKTHROUGH:
            return caller == "CharacterGrowthService";
        case CONSUME_REASON_VARIANT_UNLOCK:
            return caller == "SkillSystemService";
        case CONSUME_REASON_OTHER:
            return caller == "TowerClimbService" || caller == "SeasonService" ||
                   caller == "SteamService" || caller == "AntiCheatService" ||
                   caller == "AdminTool";
        default:
            return false;
    }
}
}

grpc::Status ItemServiceImpl::ConsumeItems(
    grpc::ServerContext* context,
    const ::ItemService::ConsumeItemsRequest* request,
    ::ItemService::ConsumeItemsResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "ConsumeItems", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || request->items().empty() ||
        request->items_size() > kMaxGrantItems || !ValidateId(request->idempotency_key()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const std::string caller = guard_.CallerName(context);
    if (!ConsumeCallerAllowed(request->reason(), caller))
    {
        LOG_WARN("ConsumeItems rejected: caller='{}' reason={} (CALLER_NOT_ALLOWED)", caller,
                 static_cast<int32_t>(request->reason()));
        return grpc::Status(grpc::StatusCode::PERMISSION_DENIED, ItemCallGuard::kRejectedReason);
    }

    ConsumeRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.reason = static_cast<int32_t>(request->reason());
    repo_request.idempotency_key = request->idempotency_key();
    repo_request.expected_inventory_version = request->inventory_version();

    // 支持两种扣减口径：
    // 1) 指定 instance_id（精确到实例）；
    // 2) 只给 item_id（8001 突破 / 8002 变体解锁按材料道具扣），由服务层展开为
    //    该道具的若干实例，展开后仍走同一条原子 Consume 链路。
    // 多条请求行可能命中同一实例（例如突破材料写两次 3001），按实例合并为一行，
    // 否则仓库会把重复 instance_id 判为非法参数。
    std::vector<ItemInstanceRecord> inventory;
    std::unordered_map<std::string, uint32_t> taken_by_instance;
    std::unordered_map<std::string, size_t> merged_line_index;
    auto add_consume_line = [&repo_request, &merged_line_index](const std::string& instance_id,
                                                                uint32_t item_id, uint32_t count) {
        auto it = merged_line_index.find(instance_id);
        if (it != merged_line_index.end())
        {
            repo_request.items[it->second].count += count;
            return;
        }
        merged_line_index.emplace(instance_id, repo_request.items.size());
        ConsumeItemInput input;
        input.instance_id = instance_id;
        input.item_id = item_id;
        input.count = count;
        repo_request.items.push_back(input);
    };
    for (const auto& item : request->items())
    {
        if (item.count() == 0 || (item.instance_id().empty() && item.item_id() == 0))
        {
            response->set_error_code(ErrorCode::INVALID_PARAMETER);
            return grpc::Status::OK;
        }

        if (!item.instance_id().empty())
        {
            if (item.item_id() == 0)
            {
                response->set_error_code(ErrorCode::INVALID_PARAMETER);
                return grpc::Status::OK;
            }
            add_consume_line(item.instance_id(), item.item_id(), item.count());
            continue;
        }

        if (inventory.empty())
        {
            inventory = repository_->GetInventory(request->steam_id());
        }

        uint32_t remaining = item.count();
        for (const auto& instance : inventory)
        {
            if (remaining == 0)
            {
                break;
            }
            if (instance.item_id != item.item_id() || instance.slot_index >= 0)
            {
                continue;
            }
            uint32_t available = instance.count;
            auto used = taken_by_instance.find(instance.instance_id);
            if (used != taken_by_instance.end())
            {
                available = available > used->second ? available - used->second : 0;
            }
            if (available == 0)
            {
                continue;
            }
            const uint32_t take = std::min(available, remaining);
            add_consume_line(instance.instance_id, instance.item_id, take);
            taken_by_instance[instance.instance_id] += take;
            remaining -= take;
        }

        if (remaining != 0)
        {
            response->set_error_code(ErrorCode::ITEMS_INSUFFICIENT);
            return grpc::Status::OK;
        }
    }

    const ConsumeResult result = repository_->Consume(repo_request);
    response->set_error_code(result.error_code);
    response->set_result_sig(result.result_sig);
    response->set_replayed(result.replayed);
    response->set_inventory_version(result.inventory_version);

    LOG_INFO("ConsumeItems: steam_id={}, reason={}, items={}, error={}, replayed={}, version={}",
             request->steam_id(), repo_request.reason, request->items_size(), result.error_code,
             result.replayed, result.inventory_version);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetMailbox(
    grpc::ServerContext* context,
    const ::ItemService::GetMailboxRequest* request,
    ::ItemService::GetMailboxResponse* response)
{
    (void)context;
    if (request->steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const uint32_t limit = NormalizeLimit(request->limit(), kDefaultPageSize, kMaxLedgerLimit);
    const MailboxPage page = repository_->GetMailbox(request->steam_id(), request->offset(), limit,
                                                     request->include_expired());
    response->set_error_code(0);
    response->set_total(page.total);
    for (const auto& mail : page.mails)
    {
        FillMailSummary(mail, response->add_mails());
    }

    LOG_INFO("GetMailbox: steam_id={}, offset={}, limit={}, total={}, returned={}",
             request->steam_id(), request->offset(), limit, page.total, page.mails.size());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::ClaimMail(
    grpc::ServerContext* context,
    const ::ItemService::ClaimMailRequest* request,
    ::ItemService::ClaimMailResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "ClaimMail", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 ||
        (!request->idempotency_key().empty() && !ValidateId(request->idempotency_key())) ||
        (!request->mail_id().empty() && !ValidateId(request->mail_id())))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const ClaimResult result =
        repository_->ClaimMail(request->steam_id(), request->mail_id(), request->idempotency_key());
    response->set_error_code(result.error_code);
    response->set_total_item_count(result.total_item_count);
    for (const auto& instance_id : result.granted_instance_ids)
    {
        response->add_granted_instance_ids(instance_id);
    }

    LOG_INFO("ClaimMail: steam_id={}, mail={}, items={}, error={}", request->steam_id(),
             request->mail_id().empty() ? "<all>" : request->mail_id(), result.total_item_count,
             result.error_code);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::RevokeMail(
    grpc::ServerContext* context,
    const ::ItemService::RevokeMailRequest* request,
    ::ItemService::RevokeMailResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "RevokeMail", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || !ValidateId(request->mail_id()) ||
        (!request->idempotency_key().empty() && !ValidateId(request->idempotency_key())) ||
        request->reason().size() > 255)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    RevokeRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.mail_id = request->mail_id();
    repo_request.reason = request->reason();
    repo_request.idempotency_key = request->idempotency_key();

    const RevokeResult result = repository_->RevokeMail(repo_request);
    response->set_error_code(result.error_code);
    response->set_revoked(result.revoked);
    response->set_replayed(result.replayed);

    LOG_INFO("RevokeMail: steam_id={}, mail={}, error={}, replayed={}", request->steam_id(),
             request->mail_id(), result.error_code, result.replayed);
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::GetTowerGateStatus(
    grpc::ServerContext* context,
    const ::ItemService::GetTowerGateStatusRequest* request,
    ::ItemService::GetTowerGateStatusResponse* response)
{
    (void)context;
    if (request->steam_id() == 0 || request->tower_id().empty())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const std::vector<GateRecord> gates =
        repository_->GetTowerGates(request->steam_id(), request->tower_id());
    response->set_error_code(0);
    response->set_tower_id(request->tower_id());
    for (const auto& gate : gates)
    {
        FillGate(gate, response->add_gates());
    }

    LOG_INFO("GetTowerGateStatus: steam_id={}, tower={}, gates={}", request->steam_id(),
             request->tower_id(), gates.size());
    return grpc::Status::OK;
}

grpc::Status ItemServiceImpl::UnlockTowerGate(
    grpc::ServerContext* context,
    const ::ItemService::UnlockTowerGateRequest* request,
    ::ItemService::UnlockTowerGateResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotInternal(context, "UnlockTowerGate", &denied))
    {
        return denied;
    }

    if (request->steam_id() == 0 || request->tower_id().empty() || request->gate_id() == 0 ||
        !ValidateId(request->idempotency_key()))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    // 门归属校验：塔门只能按配置里的 tower_id -> gate_id 解锁，
    // 未收录的塔与门号不符的请求一律拒绝（fail-closed），不依客户端自报的门号落库。
    uint32_t mapped_gate_id = 0;
    const bool tower_known =
        gate_catalog_ && gate_catalog_->FindGateId(request->tower_id(), &mapped_gate_id);
    if (!tower_known || mapped_gate_id != request->gate_id())
    {
        const std::string configured_gate =
            tower_known ? std::to_string(mapped_gate_id) : std::string("<tower not configured>");
        LOG_WARN("UnlockTowerGate rejected: steam_id={}, tower='{}', gate_id={}, configured_gate={} "
                 "(GATE_NOT_OWNED_BY_TOWER)",
                 request->steam_id(), request->tower_id(), request->gate_id(), configured_gate);
        response->set_error_code(ErrorCode::GATE_NOT_OWNED_BY_TOWER);
        return grpc::Status::OK;
    }

    UnlockGateRequest repo_request;
    repo_request.steam_id = request->steam_id();
    repo_request.tower_id = request->tower_id();
    repo_request.gate_id = request->gate_id();
    repo_request.collected_fragments = request->collected_fragments();
    repo_request.idempotency_key = request->idempotency_key();

    const UnlockGateResult result = repository_->UnlockTowerGate(repo_request);
    response->set_error_code(result.error_code);
    response->set_replayed(result.replayed);
    FillGate(result.gate, response->mutable_gate());

    LOG_INFO("UnlockTowerGate: steam_id={}, tower={}, gate={}, shards={}, error={}, replayed={}",
             request->steam_id(), request->tower_id(), request->gate_id(),
             request->collected_fragments(), result.error_code, result.replayed);
    return grpc::Status::OK;
}
