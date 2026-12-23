#include "CosmeticServiceImpl.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <openssl/sha.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace
{
constexpr uint32_t kDefaultPageSize = 100;
constexpr uint32_t kMaxPageSize = 200;
constexpr uint32_t kDefaultBatchSize = 100;
constexpr uint32_t kMaxBatchSize = 500;

bool IsValidId(const std::string& value, size_t max_length)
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

// grant_id 由幂等键派生，保证同一幂等键重复调用得到同一 id
std::string MakeGrantId(const std::string& prefix, const std::string& material)
{
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(material.data()), material.size(), digest);

    static const char* kHex = "0123456789abcdef";
    std::string result = prefix;
    result.reserve(prefix.size() + 32);
    for (int index = 0; index < 16; ++index)
    {
        result.push_back(kHex[digest[index] >> 4]);
        result.push_back(kHex[digest[index] & 0x0F]);
    }
    return result;
}

bool SameGrantPayload(const CosmeticActionRecord& stored,
                      const ::CosmeticService::GrantCosmeticRequest& request)
{
    return stored.steam_id == request.steam_id() && stored.cosmetic_id == request.cosmetic_id() &&
           stored.run_id == request.run_id() && stored.drop_uid == request.drop_uid();
}
}

CosmeticServiceImpl::CosmeticServiceImpl(std::shared_ptr<ICosmeticRepository> repository,
                                         std::shared_ptr<const CosmeticCatalog> catalog,
                                         std::shared_ptr<ISteamInventoryGateway> steam_gateway,
                                         std::string internal_token)
    : repository_(std::move(repository)),
      catalog_(std::move(catalog)),
      steam_gateway_(std::move(steam_gateway)),
      guard_(std::move(internal_token))
{
}

bool CosmeticServiceImpl::RejectIfNotAllowed(grpc::ServerContext* context, const char* method,
                                             grpc::Status* status) const
{
    if (guard_.IsAllowedCall(context))
    {
        return false;
    }

    LOG_WARN("{} rejected: caller='{}' (CALLER_NOT_ALLOWED)", method, guard_.CallerName(context));
    *status = grpc::Status(grpc::StatusCode::PERMISSION_DENIED, CosmeticCallGuard::kRejectedReason);
    return true;
}

int32_t CosmeticServiceImpl::RemoveSteamItemFor(uint64_t steam_id,
                                                const CosmeticInventoryRecord& record,
                                                const char* rpc_name)
{
    // steam_item_id=0 表示 Steam 侧尚未回填，没有可撤对象；只改本地镜像并留日志
    if (record.steam_item_id == 0)
    {
        LOG_WARN("{}: steam_item_id=0 (not backfilled), skip Steam remove, steam_id={}, grant_id={}",
                 rpc_name, steam_id, record.grant_id);
        return 0;
    }

    if (!steam_gateway_ || !steam_gateway_->Available())
    {
        LOG_ERROR("{}: Steam Inventory unavailable, cannot remove item, steam_id={}, grant_id={}",
                  rpc_name, steam_id, record.grant_id);
        return ErrorCode::SERVICE_UNAVAILABLE;
    }

    std::string error;
    if (!steam_gateway_->RemoveItem(steam_id, record.steam_item_id, &error))
    {
        LOG_ERROR("{}: Steam remove failed, steam_id={}, grant_id={}, error={}", rpc_name,
                  steam_id, record.grant_id, error);
        return ErrorCode::SERVICE_UNAVAILABLE;
    }
    return 0;
}

void CosmeticServiceImpl::FillInventory(const CosmeticInventoryRecord& record,
                                        ::CosmeticService::CosmeticItem* target)
{
    target->set_cosmetic_id(record.cosmetic_id);
    target->set_steam_item_id(record.steam_item_id);
    target->set_state(static_cast<::CosmeticService::CosmeticState>(record.state));
    target->set_grant_id(record.grant_id);
    target->set_acquired_at(record.acquired_at);
}

grpc::Status CosmeticServiceImpl::GetCosmeticCatalog(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::GetCosmeticCatalogRequest* request,
    ::CosmeticService::GetCosmeticCatalogResponse* response)
{
    if (!catalog_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const uint32_t current_version = catalog_->ContentVersion();
    const uint32_t requested_version = request->content_version();
    // 最小口径：只支持“当前版本”（0）或显式指定当前版本，其他版本不回退
    if (requested_version != 0 && requested_version != current_version)
    {
        LOG_WARN("GetCosmeticCatalog: unsupported content_version={}, current={}",
                 requested_version, current_version);
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        response->set_content_version(current_version);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_content_version(current_version);
    for (const auto& entry : catalog_->Entries())
    {
        auto* target = response->add_entries();
        target->set_cosmetic_id(entry.cosmetic_id);
        target->set_itemdefid(entry.itemdefid);
        target->set_name_key(entry.name_key);
        target->set_set_id(entry.set_id);
        target->set_rarity(entry.rarity);
        target->set_tradable(entry.tradable);
        target->set_marketable(entry.marketable);
        target->set_content_version(entry.content_version);
    }
    return grpc::Status::OK;
}

grpc::Status CosmeticServiceImpl::GetCosmeticInventory(
    grpc::ServerContext* /*context*/,
    const ::CosmeticService::GetCosmeticInventoryRequest* request,
    ::CosmeticService::GetCosmeticInventoryResponse* response)
{
    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }
    if (request->steam_id() == 0)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    const uint32_t limit = NormalizeLimit(request->limit(), kDefaultPageSize, kMaxPageSize);
    uint32_t total = 0;
    const auto items = repository_->ListInventory(request->steam_id(), request->offset(), limit,
                                                 &total);

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_total(total);
    response->set_last_synced_at(repository_->LastSyncedAt(request->steam_id()));
    for (const auto& item : items)
    {
        FillInventory(item, response->add_items());
    }
    return grpc::Status::OK;
}

grpc::Status CosmeticServiceImpl::GrantCosmetic(
    grpc::ServerContext* context,
    const ::CosmeticService::GrantCosmeticRequest* request,
    ::CosmeticService::GrantCosmeticResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotAllowed(context, "GrantCosmetic", &denied))
    {
        return denied;
    }

    if (!repository_ || !catalog_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const std::string& cosmetic_id = request->cosmetic_id();
    const std::string& idempotency_key = request->idempotency_key();
    if (request->steam_id() == 0 ||
        !IsValidId(cosmetic_id, COSMETIC_MAX_ID_LENGTH) ||
        !IsValidId(idempotency_key, COSMETIC_MAX_KEY_LENGTH) ||
        request->run_id().size() > COSMETIC_MAX_ID_LENGTH ||
        request->drop_uid().size() > COSMETIC_MAX_KEY_LENGTH)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    CosmeticCatalogEntryRecord entry;
    if (!catalog_->Find(cosmetic_id, &entry))
    {
        LOG_WARN("GrantCosmetic: unknown cosmetic_id={} (catalog has {} entries)", cosmetic_id,
                 catalog_->Entries().size());
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    // 幂等重放：同一 key 必须对应同一请求体
    if (auto existing = repository_->FindAction(idempotency_key); existing.has_value())
    {
        if (existing->action != COSMETIC_ACTION_GRANT || !SameGrantPayload(*existing, *request))
        {
            LOG_WARN("GrantCosmetic: idempotency conflict, key={}", idempotency_key);
            response->set_error_code(ErrorCode::IDEMPOTENCY_CONFLICT);
            return grpc::Status::OK;
        }

        response->set_error_code(ErrorCode::SUCCESS);
        response->set_grant_id(existing->grant_id);
        response->set_steam_item_id(existing->steam_item_id);
        response->set_state(static_cast<::CosmeticService::CosmeticState>(existing->state));
        response->set_replayed(true);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    uint64_t steam_item_id = 0;
    if (steam_gateway_ && steam_gateway_->Available())
    {
        std::string error;
        steam_item_id = steam_gateway_->AddItem(request->steam_id(), cosmetic_id, idempotency_key,
                                                &error);
        if (steam_item_id == 0)
        {
            // 契约允许 steam_item_id=0（尚未回填）：本地先记账，Steam 侧由对账任务补发
            LOG_WARN("GrantCosmetic: Steam add item failed/pending, steam_id={}, cosmetic_id={}, "
                     "error={}",
                     request->steam_id(), cosmetic_id, error);
        }
    }

    CosmeticActionRecord action;
    action.idempotency_key = idempotency_key;
    action.action = COSMETIC_ACTION_GRANT;
    action.grant_id = MakeGrantId("cg", std::to_string(request->steam_id()) + "|" + cosmetic_id +
                                            "|" + idempotency_key);
    action.steam_id = request->steam_id();
    action.cosmetic_id = cosmetic_id;
    action.run_id = request->run_id();
    action.drop_uid = request->drop_uid();
    action.steam_item_id = steam_item_id;
    action.state = COSMETIC_STATE_OWNED;
    action.created_at = now;

    CosmeticInventoryRecord inventory;
    inventory.grant_id = action.grant_id;
    inventory.cosmetic_id = cosmetic_id;
    inventory.steam_item_id = steam_item_id;
    inventory.state = COSMETIC_STATE_OWNED;
    inventory.acquired_at = now;
    inventory.updated_at = now;
    inventory.last_synced_at = 0;

    if (!repository_->CreateGrant(action, inventory))
    {
        // 并发下同一幂等键被抢占：读回首次结果，仍不重复发放
        if (auto existing = repository_->FindAction(idempotency_key);
            existing.has_value() && existing->action == COSMETIC_ACTION_GRANT &&
            SameGrantPayload(*existing, *request))
        {
            response->set_error_code(ErrorCode::SUCCESS);
            response->set_grant_id(existing->grant_id);
            response->set_steam_item_id(existing->steam_item_id);
            response->set_state(static_cast<::CosmeticService::CosmeticState>(existing->state));
            response->set_replayed(true);
            return grpc::Status::OK;
        }

        LOG_ERROR("GrantCosmetic: persist failed, steam_id={}, cosmetic_id={}", request->steam_id(),
                  cosmetic_id);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_grant_id(action.grant_id);
    response->set_steam_item_id(steam_item_id);
    response->set_state(::CosmeticService::COSMETIC_STATE_OWNED);
    response->set_replayed(false);

    LOG_INFO("GrantCosmetic: steam_id={}, cosmetic_id={}, grant_id={}, run_id={}, drop_uid={}",
             request->steam_id(), cosmetic_id, action.grant_id, request->run_id(),
             request->drop_uid());
    return grpc::Status::OK;
}

grpc::Status CosmeticServiceImpl::RevokeCosmetic(
    grpc::ServerContext* context,
    const ::CosmeticService::RevokeCosmeticRequest* request,
    ::CosmeticService::RevokeCosmeticResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotAllowed(context, "RevokeCosmetic", &denied))
    {
        return denied;
    }

    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const std::string& grant_id = request->grant_id();
    const std::string& idempotency_key = request->idempotency_key();
    if (request->steam_id() == 0 || !IsValidId(grant_id, COSMETIC_MAX_ID_LENGTH) ||
        !IsValidId(idempotency_key, COSMETIC_MAX_KEY_LENGTH) ||
        request->reason().size() > COSMETIC_MAX_REASON_LENGTH)
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    if (auto existing = repository_->FindAction(idempotency_key); existing.has_value())
    {
        if (existing->action != COSMETIC_ACTION_REVOKE || existing->steam_id != request->steam_id() ||
            existing->grant_id != grant_id)
        {
            LOG_WARN("RevokeCosmetic: idempotency conflict, key={}", idempotency_key);
            response->set_error_code(ErrorCode::IDEMPOTENCY_CONFLICT);
            return grpc::Status::OK;
        }

        response->set_error_code(ErrorCode::SUCCESS);
        response->set_revoked(true);
        response->set_replayed(true);
        return grpc::Status::OK;
    }

    const auto inventory = repository_->FindInventory(request->steam_id(), grant_id);
    if (!inventory.has_value())
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    // 已撤销：状态已达成，按幂等语义返回 replayed，不重复写审计
    if (inventory->state == COSMETIC_STATE_REVOKED)
    {
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_revoked(true);
        response->set_replayed(true);
        return grpc::Status::OK;
    }

    // C-2：撤销前先调 Steam 撤物，失败则不落状态（steam_item_id=0 表示无 Steam 物品可撤）
    const int32_t remove_error = RemoveSteamItemFor(request->steam_id(), *inventory,
                                                    "RevokeCosmetic");
    if (remove_error != 0)
    {
        response->set_error_code(remove_error);
        response->set_revoked(false);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    CosmeticActionRecord action;
    action.idempotency_key = idempotency_key;
    action.action = COSMETIC_ACTION_REVOKE;
    action.grant_id = grant_id;
    action.steam_id = request->steam_id();
    action.cosmetic_id = inventory->cosmetic_id;
    action.steam_item_id = inventory->steam_item_id;
    action.state = COSMETIC_STATE_REVOKED;
    action.reason = request->reason();
    action.created_at = now;

    if (!repository_->ApplyStateChange(action, COSMETIC_STATE_REVOKED, now))
    {
        if (auto existing = repository_->FindAction(idempotency_key);
            existing.has_value() && existing->action == COSMETIC_ACTION_REVOKE)
        {
            response->set_error_code(ErrorCode::SUCCESS);
            response->set_revoked(true);
            response->set_replayed(true);
            return grpc::Status::OK;
        }

        LOG_ERROR("RevokeCosmetic: persist failed, steam_id={}, grant_id={}", request->steam_id(),
                  grant_id);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        response->set_revoked(false);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_revoked(true);
    response->set_replayed(false);
    LOG_INFO("RevokeCosmetic: steam_id={}, grant_id={}, reason={}", request->steam_id(), grant_id,
             request->reason());
    return grpc::Status::OK;
}

int32_t CosmeticServiceImpl::SyncPlayer(uint64_t steam_id,
                                        ::CosmeticService::SyncInventoryResponse* response)
{
    std::vector<SteamInventorySnapshot> steam_items;
    std::string error;
    if (!steam_gateway_->GetAllItems(steam_id, &steam_items, &error))
    {
        LOG_ERROR("SyncInventory: Steam snapshot failed, steam_id={}, error={}", steam_id, error);
        return ErrorCode::SERVICE_UNAVAILABLE;
    }

    const uint64_t now = GetCurrentTimestamp();
    const auto local_items = repository_->ListAll(steam_id);

    std::set<uint64_t> present_steam_ids;
    for (const auto& item : steam_items)
    {
        if (item.steam_item_id == 0 || item.cosmetic_id.empty())
        {
            continue;
        }
        present_steam_ids.insert(item.steam_item_id);

        CosmeticInventoryRecord record;
        record.grant_id = MakeGrantId("cs", std::to_string(steam_id) + "|" +
                                               std::to_string(item.steam_item_id));
        record.cosmetic_id = item.cosmetic_id;
        record.steam_item_id = item.steam_item_id;
        record.state = COSMETIC_STATE_OWNED;
        record.acquired_at = now;
        record.updated_at = now;
        record.last_synced_at = now;

        if (repository_->UpsertSteamItem(steam_id, record, now))
        {
            response->set_added_count(response->added_count() + 1);
        }
        response->set_synced_count(response->synced_count() + 1);
    }

    for (const auto& record : local_items)
    {
        // steam_item_id=0 的是本地已发放但尚未回填的条目，不能据此判定 Steam 侧丢失
        if (record.state != COSMETIC_STATE_OWNED || record.steam_item_id == 0)
        {
            continue;
        }
        if (present_steam_ids.count(record.steam_item_id) > 0)
        {
            continue;
        }
        if (repository_->MarkRevoked(steam_id, record.grant_id, now))
        {
            response->set_removed_count(response->removed_count() + 1);
        }
    }

    response->set_drifted_count(response->added_count() + response->removed_count());
    repository_->TouchSyncedAt(steam_id, now);
    response->set_last_synced_at(std::max(response->last_synced_at(), now));
    return 0;
}

int32_t CosmeticServiceImpl::SyncBatch(uint32_t batch_size,
                                       ::CosmeticService::SyncInventoryResponse* response)
{
    const auto steam_ids = repository_->ListTrackedSteamIds(batch_size);
    for (uint64_t steam_id : steam_ids)
    {
        const int32_t error = SyncPlayer(steam_id, response);
        if (error != 0)
        {
            return error;
        }
    }
    LOG_INFO("SyncInventory(batch): players={}, synced={}, added={}, removed={}", steam_ids.size(),
             response->synced_count(), response->added_count(), response->removed_count());
    return 0;
}

grpc::Status CosmeticServiceImpl::SyncInventory(
    grpc::ServerContext* context,
    const ::CosmeticService::SyncInventoryRequest* request,
    ::CosmeticService::SyncInventoryResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotAllowed(context, "SyncInventory", &denied))
    {
        return denied;
    }

    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }
    if (!steam_gateway_ || !steam_gateway_->Available())
    {
        // 没有 Steam 快照就不可能有真实差异，明确报不可用而不是返回 0 差异
        LOG_WARN("SyncInventory rejected: Steam Inventory gateway is unavailable");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    int32_t error = 0;
    if (request->steam_id() != 0)
    {
        error = SyncPlayer(request->steam_id(), response);
    }
    else
    {
        const uint32_t batch_size =
            NormalizeLimit(request->batch_size(), kDefaultBatchSize, kMaxBatchSize);
        error = SyncBatch(batch_size, response);
    }

    response->set_error_code(error);
    return grpc::Status::OK;
}

grpc::Status CosmeticServiceImpl::ReconcileMarket(
    grpc::ServerContext* context,
    const ::CosmeticService::ReconcileMarketRequest* request,
    ::CosmeticService::ReconcileMarketResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotAllowed(context, "ReconcileMarket", &denied))
    {
        return denied;
    }

    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }
    if (request->steam_id() == 0 || request->window_start() == 0 ||
        request->window_end() <= request->window_start())
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }
    if (!steam_gateway_ || !steam_gateway_->Available())
    {
        LOG_WARN("ReconcileMarket rejected: Steam market gateway is unavailable");
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    std::vector<MarketChangeRecord> changes;
    std::string error;
    if (!steam_gateway_->GetMarketChanges(request->steam_id(), request->window_start(),
                                          request->window_end(), &changes, &error))
    {
        LOG_ERROR("ReconcileMarket: Steam market query failed, steam_id={}, error={}",
                  request->steam_id(), error);
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    uint32_t changed_count = 0;
    for (const auto& change : changes)
    {
        if (change.steam_item_id == 0)
        {
            continue;
        }
        if (repository_->RecordMarketChange(request->steam_id(), change, request->window_start(),
                                           request->window_end(), now))
        {
            ++changed_count;
            auto* target = response->add_changes();
            target->set_cosmetic_id(change.cosmetic_id);
            target->set_steam_item_id(change.steam_item_id);
            target->set_owner_steam_id(change.owner_steam_id);
            target->set_changed_at(change.changed_at);
        }
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_changed_count(changed_count);
    LOG_INFO("ReconcileMarket: steam_id={}, window=[{}, {}), source_changes={}, recorded={}",
             request->steam_id(), request->window_start(), request->window_end(), changes.size(),
             changed_count);
    return grpc::Status::OK;
}

grpc::Status CosmeticServiceImpl::ApplyRefund(
    grpc::ServerContext* context,
    const ::CosmeticService::ApplyRefundRequest* request,
    ::CosmeticService::ApplyRefundResponse* response)
{
    grpc::Status denied;
    if (RejectIfNotAllowed(context, "ApplyRefund", &denied))
    {
        return denied;
    }

    if (!repository_)
    {
        response->set_error_code(ErrorCode::SERVICE_UNAVAILABLE);
        return grpc::Status::OK;
    }

    const std::string& external_ref = request->external_ref();
    const std::string& idempotency_key = request->idempotency_key();
    if (request->steam_id() == 0 ||
        !IsValidId(external_ref, COSMETIC_MAX_EXTERNAL_REF_LENGTH) ||
        !IsValidId(idempotency_key, COSMETIC_MAX_KEY_LENGTH))
    {
        response->set_error_code(ErrorCode::INVALID_PARAMETER);
        return grpc::Status::OK;
    }

    if (auto existing = repository_->FindAction(idempotency_key); existing.has_value())
    {
        if (existing->action != COSMETIC_ACTION_REFUND ||
            existing->steam_id != request->steam_id() ||
            existing->external_ref != external_ref)
        {
            LOG_WARN("ApplyRefund: idempotency conflict, key={}", idempotency_key);
            response->set_error_code(ErrorCode::IDEMPOTENCY_CONFLICT);
            return grpc::Status::OK;
        }

        response->set_error_code(ErrorCode::SUCCESS);
        response->set_grant_id(existing->grant_id);
        response->set_state(static_cast<::CosmeticService::CosmeticState>(existing->state));
        response->set_replayed(true);
        return grpc::Status::OK;
    }

    // C-1：退款单号 (steam_id, external_ref) 天然幂等，换 idempotency_key 也只返回首次结果
    if (auto ticket = repository_->FindRefund(request->steam_id(), external_ref);
        ticket.has_value())
    {
        LOG_INFO("ApplyRefund: replayed by external_ref, steam_id={}, external_ref={}, key={}",
                 request->steam_id(), external_ref, idempotency_key);
        response->set_error_code(ErrorCode::SUCCESS);
        response->set_grant_id(ticket->grant_id);
        response->set_state(static_cast<::CosmeticService::CosmeticState>(ticket->state));
        response->set_replayed(true);
        return grpc::Status::OK;
    }

    // 最小口径：proto 未给 grant_id，退款按该玩家最近一笔 OWNED 发放执行
    const auto latest = repository_->LatestOwned(request->steam_id());
    if (!latest.has_value())
    {
        response->set_error_code(ErrorCode::RESOURCE_NOT_FOUND);
        return grpc::Status::OK;
    }

    // C-2：与 RevokeCosmetic 对齐，先调 Steam 撤物，失败返回 SERVICE_UNAVAILABLE 且不落状态
    const int32_t remove_error =
        RemoveSteamItemFor(request->steam_id(), *latest, "ApplyRefund");
    if (remove_error != 0)
    {
        response->set_error_code(remove_error);
        return grpc::Status::OK;
    }

    const uint64_t now = GetCurrentTimestamp();
    CosmeticActionRecord action;
    action.idempotency_key = idempotency_key;
    action.action = COSMETIC_ACTION_REFUND;
    action.grant_id = latest->grant_id;
    action.steam_id = request->steam_id();
    action.cosmetic_id = latest->cosmetic_id;
    action.steam_item_id = latest->steam_item_id;
    action.state = COSMETIC_STATE_REVOKED;
    action.reason = "refund";
    action.external_ref = external_ref;
    action.created_at = now;

    if (!repository_->ApplyStateChange(action, COSMETIC_STATE_REVOKED, now))
    {
        // 并发下同一退款单被抢占：读回首次结果，绝不再撤第二笔
        if (auto ticket = repository_->FindRefund(request->steam_id(), external_ref);
            ticket.has_value())
        {
            response->set_error_code(ErrorCode::SUCCESS);
            response->set_grant_id(ticket->grant_id);
            response->set_state(static_cast<::CosmeticService::CosmeticState>(ticket->state));
            response->set_replayed(true);
            return grpc::Status::OK;
        }

        LOG_ERROR("ApplyRefund: persist failed, steam_id={}, external_ref={}", request->steam_id(),
                  external_ref);
        response->set_error_code(ErrorCode::DATABASE_ERROR);
        return grpc::Status::OK;
    }

    response->set_error_code(ErrorCode::SUCCESS);
    response->set_grant_id(latest->grant_id);
    response->set_state(::CosmeticService::COSMETIC_STATE_REVOKED);
    response->set_replayed(false);

    LOG_INFO("ApplyRefund: steam_id={}, grant_id={}, external_ref={}", request->steam_id(),
             latest->grant_id, external_ref);
    return grpc::Status::OK;
}
