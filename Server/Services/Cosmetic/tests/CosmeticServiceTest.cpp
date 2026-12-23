#include <gtest/gtest.h>

#include "CosmeticBackfill.h"
#include "CosmeticCallGuard.h"
#include "CosmeticCatalog.h"
#include "CosmeticServiceImpl.h"
#include "InMemoryCosmeticRepository.h"
#include "ISteamInventoryGateway.h"
#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace
{
constexpr uint64_t kSteamId = 76561198000000001ULL;
constexpr uint64_t kOtherSteamId = 76561198000000002ULL;
constexpr const char* kInternalToken = "test-internal-token";
constexpr uint32_t kContentVersion = 3;

CosmeticCatalogEntryRecord MakeEntry(const std::string& cosmetic_id, uint64_t itemdefid,
                                     uint32_t rarity)
{
    CosmeticCatalogEntryRecord entry;
    entry.cosmetic_id = cosmetic_id;
    entry.itemdefid = itemdefid;
    entry.name_key = "cosmetic." + cosmetic_id;
    entry.rarity = rarity;
    entry.tradable = true;
    entry.marketable = true;
    entry.content_version = kContentVersion;
    return entry;
}

// 可配置的 Steam 端口替身：默认不可用（对应仓库未接 Steamworks SDK 的真实现状）
class FakeSteamInventoryGateway final : public ISteamInventoryGateway
{
public:
    bool available = false;
    bool add_fails = false;
    bool remove_fails = false;
    bool snapshot_fails = false;
    bool market_fails = false;
    uint64_t next_item_id = 5001;
    int add_attempts = 0;
    int add_calls = 0;
    std::set<std::string> fail_cosmetic_ids;
    std::vector<uint64_t> removed_item_ids;
    std::map<uint64_t, std::vector<SteamInventorySnapshot>> snapshots;
    std::vector<MarketChangeRecord> market_changes;

    bool Available() const override { return available; }

    uint64_t AddItem(uint64_t steam_id, const std::string& cosmetic_id,
                     const std::string& idempotency_key, std::string* error) override
    {
        (void)steam_id;
        (void)idempotency_key;
        ++add_attempts;
        if (!available || add_fails || fail_cosmetic_ids.count(cosmetic_id) > 0)
        {
            if (error != nullptr)
            {
                *error = "fake add failure";
            }
            return 0;
        }
        ++add_calls;
        return next_item_id++;
    }

    bool RemoveItem(uint64_t steam_id, uint64_t steam_item_id, std::string* error) override
    {
        (void)steam_id;
        if (!available || remove_fails)
        {
            if (error != nullptr)
            {
                *error = "fake remove failure";
            }
            return false;
        }
        removed_item_ids.push_back(steam_item_id);
        return true;
    }

    bool GetAllItems(uint64_t steam_id, std::vector<SteamInventorySnapshot>* items,
                     std::string* error) override
    {
        if (!available || snapshot_fails)
        {
            if (error != nullptr)
            {
                *error = "fake snapshot failure";
            }
            return false;
        }
        items->clear();
        const auto it = snapshots.find(steam_id);
        if (it != snapshots.end())
        {
            *items = it->second;
        }
        return true;
    }

    bool GetMarketChanges(uint64_t steam_id, uint64_t window_start, uint64_t window_end,
                          std::vector<MarketChangeRecord>* changes, std::string* error) override
    {
        (void)steam_id;
        (void)window_start;
        (void)window_end;
        if (!available || market_fails)
        {
            if (error != nullptr)
            {
                *error = "fake market failure";
            }
            return false;
        }
        *changes = market_changes;
        return true;
    }
};

class CosmeticServiceTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        repository_ = std::make_shared<InMemoryCosmeticRepository>();
        gateway_ = std::make_shared<FakeSteamInventoryGateway>();
        catalog_ = std::make_shared<CosmeticCatalog>(
            std::vector<CosmeticCatalogEntryRecord>{
                MakeEntry("skin_knight", 1001, 3),
                MakeEntry("pet_cat", 2001, 2),
            },
            kContentVersion);

        service_ = std::make_unique<CosmeticServiceImpl>(repository_, catalog_, gateway_,
                                                         kInternalToken);
        grpc::ServerBuilder builder;
        builder.RegisterService(service_.get());
        int port = 0;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        server_ = builder.BuildAndStart();
        ASSERT_NE(server_, nullptr);
        ASSERT_NE(port, 0);

        channel_ = grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                       grpc::InsecureChannelCredentials());
        stub_ = ::CosmeticService::CosmeticService::NewStub(channel_);
    }

    void TearDown() override
    {
        if (server_)
        {
            server_->Shutdown();
            server_.reset();
        }
    }

    static void AsInternal(grpc::ClientContext& context,
                           const std::string& caller = "TowerClimbService",
                           const std::string& token = kInternalToken)
    {
        context.AddMetadata(CosmeticCallGuard::kCallerMetadata, caller);
        context.AddMetadata(CosmeticCallGuard::kTokenMetadata, token);
    }

    grpc::Status Grant(uint64_t steam_id, const std::string& cosmetic_id,
                       const std::string& idempotency_key,
                       ::CosmeticService::GrantCosmeticResponse* response,
                       const std::string& run_id = "", const std::string& drop_uid = "",
                       bool internal = true, const std::string& caller = "TowerClimbService")
    {
        ::CosmeticService::GrantCosmeticRequest request;
        request.set_steam_id(steam_id);
        request.set_cosmetic_id(cosmetic_id);
        request.set_run_id(run_id);
        request.set_drop_uid(drop_uid);
        request.set_idempotency_key(idempotency_key);

        grpc::ClientContext context;
        if (internal)
        {
            AsInternal(context, caller);
        }
        return stub_->GrantCosmetic(&context, request, response);
    }

    grpc::Status Revoke(uint64_t steam_id, const std::string& grant_id,
                        const std::string& idempotency_key,
                        ::CosmeticService::RevokeCosmeticResponse* response,
                        bool internal = true)
    {
        ::CosmeticService::RevokeCosmeticRequest request;
        request.set_steam_id(steam_id);
        request.set_grant_id(grant_id);
        request.set_reason("test");
        request.set_idempotency_key(idempotency_key);

        grpc::ClientContext context;
        if (internal)
        {
            AsInternal(context);
        }
        return stub_->RevokeCosmetic(&context, request, response);
    }

    grpc::Status Refund(uint64_t steam_id, const std::string& external_ref,
                        const std::string& idempotency_key,
                        ::CosmeticService::ApplyRefundResponse* response,
                        const std::string& caller = "SteamService")
    {
        ::CosmeticService::ApplyRefundRequest request;
        request.set_steam_id(steam_id);
        request.set_external_ref(external_ref);
        request.set_idempotency_key(idempotency_key);

        grpc::ClientContext context;
        AsInternal(context, caller);
        return stub_->ApplyRefund(&context, request, response);
    }

    // 直接落一笔 pending 发放（steam_item_id=0），用于补发任务测试
    std::string SeedPendingGrant(const std::string& cosmetic_id, const std::string& key)
    {
        CosmeticActionRecord action;
        action.idempotency_key = key;
        action.action = COSMETIC_ACTION_GRANT;
        action.grant_id = "cg-" + key;
        action.steam_id = kSteamId;
        action.cosmetic_id = cosmetic_id;
        action.state = COSMETIC_STATE_OWNED;
        action.created_at = GetCurrentTimestamp();

        CosmeticInventoryRecord record;
        record.grant_id = action.grant_id;
        record.cosmetic_id = cosmetic_id;
        record.steam_item_id = 0;
        record.state = COSMETIC_STATE_OWNED;
        record.acquired_at = action.created_at;
        record.updated_at = action.created_at;

        EXPECT_TRUE(repository_->CreateGrant(action, record));
        return action.grant_id;
    }

    ::CosmeticService::GetCosmeticInventoryResponse Inventory(uint64_t steam_id)
    {
        ::CosmeticService::GetCosmeticInventoryRequest request;
        request.set_steam_id(steam_id);
        ::CosmeticService::GetCosmeticInventoryResponse response;
        grpc::ClientContext context;
        stub_->GetCosmeticInventory(&context, request, &response);
        return response;
    }

    std::shared_ptr<InMemoryCosmeticRepository> repository_;
    std::shared_ptr<FakeSteamInventoryGateway> gateway_;
    std::shared_ptr<CosmeticCatalog> catalog_;
    std::unique_ptr<CosmeticServiceImpl> service_;
    std::unique_ptr<grpc::Server> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<::CosmeticService::CosmeticService::Stub> stub_;
};
}

TEST_F(CosmeticServiceTest, CatalogServesConfiguredEntries)
{
    ::CosmeticService::GetCosmeticCatalogRequest request;
    ::CosmeticService::GetCosmeticCatalogResponse response;
    grpc::ClientContext context;
    const grpc::Status status = stub_->GetCosmeticCatalog(&context, request, &response);

    ASSERT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.content_version(), kContentVersion);
    ASSERT_EQ(response.entries_size(), 2);
    EXPECT_EQ(response.entries(0).cosmetic_id(), "skin_knight");
    EXPECT_EQ(response.entries(0).itemdefid(), 1001U);
    EXPECT_EQ(response.entries(0).content_version(), kContentVersion);
    EXPECT_TRUE(response.entries(0).tradable());
}

TEST_F(CosmeticServiceTest, CatalogRejectsUnknownContentVersion)
{
    ::CosmeticService::GetCosmeticCatalogRequest request;
    request.set_content_version(kContentVersion);  // 显式当前版本可用
    ::CosmeticService::GetCosmeticCatalogResponse response;
    grpc::ClientContext context;
    ASSERT_TRUE(stub_->GetCosmeticCatalog(&context, request, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.entries_size(), 2);

    request.set_content_version(kContentVersion + 1);
    ::CosmeticService::GetCosmeticCatalogResponse rejected;
    grpc::ClientContext rejected_context;
    ASSERT_TRUE(stub_->GetCosmeticCatalog(&rejected_context, request, &rejected).ok());
    EXPECT_EQ(rejected.error_code(), ErrorCode::INVALID_PARAMETER);
    EXPECT_EQ(rejected.entries_size(), 0);
    EXPECT_EQ(rejected.content_version(), kContentVersion);
}

TEST(CosmeticCatalogTest, MissingFileServesEmptyCatalog)
{
    const CosmeticCatalog catalog =
        CosmeticCatalog::LoadFromFile("/tmp/endless_tower_missing_cosmetic_catalog.json");
    EXPECT_TRUE(catalog.Entries().empty());
    EXPECT_EQ(catalog.ContentVersion(), 0U);
}

TEST_F(CosmeticServiceTest, GrantCreatesOwnedInventoryAndReplays)
{
    ::CosmeticService::GrantCosmeticResponse first;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-1", &first).ok());
    EXPECT_EQ(first.error_code(), ErrorCode::SUCCESS);
    EXPECT_FALSE(first.replayed());
    EXPECT_EQ(first.state(), ::CosmeticService::COSMETIC_STATE_OWNED);
    EXPECT_FALSE(first.grant_id().empty());
    EXPECT_EQ(first.steam_item_id(), 0U);  // 未接 Steam：等待回填

    ::CosmeticService::GrantCosmeticResponse replay;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-1", &replay).ok());
    EXPECT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(replay.replayed());
    EXPECT_EQ(replay.grant_id(), first.grant_id());

    const auto inventory = Inventory(kSteamId);
    EXPECT_EQ(inventory.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(inventory.total(), 1U);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_OWNED);
    EXPECT_EQ(inventory.items(0).steam_item_id(), 0U);
    EXPECT_EQ(inventory.last_synced_at(), 0U);
}

TEST_F(CosmeticServiceTest, GrantRejectsConflictingIdempotencyKey)
{
    ::CosmeticService::GrantCosmeticResponse first;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-1", &first).ok());
    ASSERT_EQ(first.error_code(), ErrorCode::SUCCESS);

    ::CosmeticService::GrantCosmeticResponse conflict;
    ASSERT_TRUE(Grant(kSteamId, "pet_cat", "key-1", &conflict).ok());
    EXPECT_EQ(conflict.error_code(), ErrorCode::IDEMPOTENCY_CONFLICT);
    EXPECT_EQ(Inventory(kSteamId).total(), 1U);
}

TEST_F(CosmeticServiceTest, GrantRejectsUnknownCosmetic)
{
    ::CosmeticService::GrantCosmeticResponse response;
    ASSERT_TRUE(Grant(kSteamId, "skin_unknown", "key-1", &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    EXPECT_EQ(Inventory(kSteamId).total(), 0U);
}

TEST_F(CosmeticServiceTest, GrantRejectsClientDirectCall)
{
    ::CosmeticService::GrantCosmeticResponse response;
    const grpc::Status status = Grant(kSteamId, "skin_knight", "key-1", &response, "", "", false);
    EXPECT_FALSE(status.ok());
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
    EXPECT_EQ(status.error_message(), CosmeticCallGuard::kRejectedReason);
}

TEST_F(CosmeticServiceTest, GrantRejectsNonWhitelistedCaller)
{
    ::CosmeticService::GrantCosmeticResponse response;
    const grpc::Status status =
        Grant(kSteamId, "skin_knight", "key-1", &response, "", "", true, "CharacterGrowthService");
    EXPECT_FALSE(status.ok());
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
}

TEST_F(CosmeticServiceTest, GrantRejectsWrongInternalToken)
{
    ::CosmeticService::GrantCosmeticRequest request;
    request.set_steam_id(kSteamId);
    request.set_cosmetic_id("skin_knight");
    request.set_idempotency_key("key-1");

    ::CosmeticService::GrantCosmeticResponse response;
    grpc::ClientContext context;
    AsInternal(context, "TowerClimbService", "wrong-token");
    const grpc::Status status = stub_->GrantCosmetic(&context, request, &response);
    EXPECT_FALSE(status.ok());
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
}

TEST_F(CosmeticServiceTest, GrantBackfillsSteamItemIdWhenGatewayAvailable)
{
    gateway_->available = true;
    gateway_->next_item_id = 7001;

    ::CosmeticService::GrantCosmeticResponse response;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-1", &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.steam_item_id(), 7001U);

    const auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).steam_item_id(), 7001U);
}

TEST_F(CosmeticServiceTest, RevokeMarksRevokedAndReplays)
{
    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-grant", &granted).ok());
    ASSERT_EQ(granted.error_code(), ErrorCode::SUCCESS);

    ::CosmeticService::RevokeCosmeticResponse revoked;
    ASSERT_TRUE(Revoke(kSteamId, granted.grant_id(), "key-revoke", &revoked).ok());
    EXPECT_EQ(revoked.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(revoked.revoked());
    EXPECT_FALSE(revoked.replayed());

    const auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_REVOKED);

    ::CosmeticService::RevokeCosmeticResponse replay;
    ASSERT_TRUE(Revoke(kSteamId, granted.grant_id(), "key-revoke", &replay).ok());
    EXPECT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(replay.revoked());
    EXPECT_TRUE(replay.replayed());

    // 换幂等键重复撤销：状态已达成，按幂等返回，不报错、不重复写
    ::CosmeticService::RevokeCosmeticResponse again;
    ASSERT_TRUE(Revoke(kSteamId, granted.grant_id(), "key-revoke-2", &again).ok());
    EXPECT_EQ(again.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(again.revoked());
    EXPECT_TRUE(again.replayed());
}

TEST_F(CosmeticServiceTest, RevokeRejectsUnknownGrant)
{
    ::CosmeticService::RevokeCosmeticResponse response;
    ASSERT_TRUE(Revoke(kSteamId, "cg-not-exist", "key-revoke", &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    EXPECT_FALSE(response.revoked());
}

TEST_F(CosmeticServiceTest, RevokeRejectsOtherPlayersGrant)
{
    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-grant", &granted).ok());

    ::CosmeticService::RevokeCosmeticResponse response;
    ASSERT_TRUE(Revoke(kOtherSteamId, granted.grant_id(), "key-revoke", &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);

    const auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_OWNED);
}

TEST_F(CosmeticServiceTest, RevokeRejectsConflictingIdempotencyKey)
{
    ::CosmeticService::GrantCosmeticResponse first;
    ::CosmeticService::GrantCosmeticResponse second;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-grant-1", &first).ok());
    ASSERT_TRUE(Grant(kSteamId, "pet_cat", "key-grant-2", &second).ok());

    ::CosmeticService::RevokeCosmeticResponse revoked;
    ASSERT_TRUE(Revoke(kSteamId, first.grant_id(), "key-revoke", &revoked).ok());
    ASSERT_EQ(revoked.error_code(), ErrorCode::SUCCESS);

    ::CosmeticService::RevokeCosmeticResponse conflict;
    ASSERT_TRUE(Revoke(kSteamId, second.grant_id(), "key-revoke", &conflict).ok());
    EXPECT_EQ(conflict.error_code(), ErrorCode::IDEMPOTENCY_CONFLICT);
}

TEST_F(CosmeticServiceTest, RevokeKeepsOwnedWhenSteamRemoveFails)
{
    gateway_->available = true;
    gateway_->next_item_id = 9001;

    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-grant", &granted).ok());
    ASSERT_EQ(granted.steam_item_id(), 9001U);

    gateway_->remove_fails = true;
    ::CosmeticService::RevokeCosmeticResponse revoked;
    ASSERT_TRUE(Revoke(kSteamId, granted.grant_id(), "key-revoke", &revoked).ok());
    EXPECT_EQ(revoked.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(revoked.revoked());

    const auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_OWNED);
}

TEST_F(CosmeticServiceTest, ApplyRefundRevokesLatestOwnedAndReplays)
{
    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-grant", &granted).ok());

    ::CosmeticService::ApplyRefundRequest request;
    request.set_steam_id(kSteamId);
    request.set_external_ref("refund-0001");
    request.set_idempotency_key("key-refund");
    ::CosmeticService::ApplyRefundResponse response;
    grpc::ClientContext context;
    AsInternal(context, "SteamService");
    ASSERT_TRUE(stub_->ApplyRefund(&context, request, &response).ok());

    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_FALSE(response.replayed());
    EXPECT_EQ(response.grant_id(), granted.grant_id());
    EXPECT_EQ(response.state(), ::CosmeticService::COSMETIC_STATE_REVOKED);

    ::CosmeticService::ApplyRefundResponse replay;
    grpc::ClientContext replay_context;
    AsInternal(replay_context, "SteamService");
    ASSERT_TRUE(stub_->ApplyRefund(&replay_context, request, &replay).ok());
    EXPECT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(replay.replayed());
    EXPECT_EQ(replay.grant_id(), granted.grant_id());

    const auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_REVOKED);
}

TEST_F(CosmeticServiceTest, ApplyRefundWithoutOwnedGrantIsRejected)
{
    ::CosmeticService::ApplyRefundRequest request;
    request.set_steam_id(kSteamId);
    request.set_external_ref("refund-0002");
    request.set_idempotency_key("key-refund");
    ::CosmeticService::ApplyRefundResponse response;
    grpc::ClientContext context;
    AsInternal(context, "SteamService");
    ASSERT_TRUE(stub_->ApplyRefund(&context, request, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
}

TEST_F(CosmeticServiceTest, ApplyRefundRejectsConflictingExternalRef)
{
    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-grant", &granted).ok());

    ::CosmeticService::ApplyRefundRequest request;
    request.set_steam_id(kSteamId);
    request.set_external_ref("refund-0001");
    request.set_idempotency_key("key-refund");
    ::CosmeticService::ApplyRefundResponse response;
    grpc::ClientContext context;
    AsInternal(context, "SteamService");
    ASSERT_TRUE(stub_->ApplyRefund(&context, request, &response).ok());
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);

    request.set_external_ref("refund-9999");
    ::CosmeticService::ApplyRefundResponse conflict;
    grpc::ClientContext conflict_context;
    AsInternal(conflict_context, "SteamService");
    ASSERT_TRUE(stub_->ApplyRefund(&conflict_context, request, &conflict).ok());
    EXPECT_EQ(conflict.error_code(), ErrorCode::IDEMPOTENCY_CONFLICT);
}

TEST_F(CosmeticServiceTest, SyncInventoryRequiresSteamGateway)
{
    ::CosmeticService::SyncInventoryRequest request;
    request.set_steam_id(kSteamId);
    ::CosmeticService::SyncInventoryResponse response;
    grpc::ClientContext context;
    AsInternal(context, "AdminTool");
    ASSERT_TRUE(stub_->SyncInventory(&context, request, &response).ok());

    EXPECT_EQ(response.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_EQ(response.synced_count(), 0U);
    EXPECT_EQ(response.drifted_count(), 0U);
}

TEST_F(CosmeticServiceTest, SyncInventoryAddsAndRemovesDrift)
{
    gateway_->available = true;
    gateway_->next_item_id = 8001;

    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-grant", &granted).ok());
    ASSERT_EQ(granted.steam_item_id(), 8001U);

    // Steam 侧只剩 7001（8001 已被移走），并新增了 pet_cat
    gateway_->snapshots[kSteamId] = {
        SteamInventorySnapshot{"pet_cat", 7001},
    };

    ::CosmeticService::SyncInventoryRequest request;
    request.set_steam_id(kSteamId);
    ::CosmeticService::SyncInventoryResponse response;
    grpc::ClientContext context;
    AsInternal(context, "AdminTool");
    ASSERT_TRUE(stub_->SyncInventory(&context, request, &response).ok());

    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.synced_count(), 1U);
    EXPECT_EQ(response.added_count(), 1U);
    EXPECT_EQ(response.removed_count(), 1U);
    EXPECT_EQ(response.drifted_count(), 2U);
    EXPECT_GT(response.last_synced_at(), 0U);

    const auto inventory = Inventory(kSteamId);
    EXPECT_EQ(inventory.total(), 2U);
    EXPECT_GT(inventory.last_synced_at(), 0U);
    std::map<uint64_t, ::CosmeticService::CosmeticState> states;
    for (const auto& item : inventory.items())
    {
        states[item.steam_item_id()] = item.state();
    }
    EXPECT_EQ(states[7001], ::CosmeticService::COSMETIC_STATE_OWNED);
    EXPECT_EQ(states[8001], ::CosmeticService::COSMETIC_STATE_REVOKED);

    // 同一快照再同步一次：不再产生差异
    ::CosmeticService::SyncInventoryResponse second;
    grpc::ClientContext second_context;
    AsInternal(second_context, "AdminTool");
    ASSERT_TRUE(stub_->SyncInventory(&second_context, request, &second).ok());
    EXPECT_EQ(second.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(second.added_count(), 0U);
    EXPECT_EQ(second.removed_count(), 0U);
    EXPECT_EQ(second.drifted_count(), 0U);
}

TEST_F(CosmeticServiceTest, SyncInventoryRejectsClientDirectCall)
{
    ::CosmeticService::SyncInventoryRequest request;
    request.set_steam_id(kSteamId);
    ::CosmeticService::SyncInventoryResponse response;
    grpc::ClientContext context;
    const grpc::Status status = stub_->SyncInventory(&context, request, &response);
    EXPECT_FALSE(status.ok());
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
}

TEST_F(CosmeticServiceTest, ReconcileMarketRequiresSteamGateway)
{
    ::CosmeticService::ReconcileMarketRequest request;
    request.set_steam_id(kSteamId);
    request.set_window_start(1700000000);
    request.set_window_end(1700003600);
    ::CosmeticService::ReconcileMarketResponse response;
    grpc::ClientContext context;
    AsInternal(context, "AdminTool");
    ASSERT_TRUE(stub_->ReconcileMarket(&context, request, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_EQ(response.changed_count(), 0U);
}

TEST_F(CosmeticServiceTest, ReconcileMarketRecordsChangesOnce)
{
    gateway_->available = true;
    gateway_->market_changes = {
        MarketChangeRecord{"skin_knight", 7001, kOtherSteamId, 1700000100},
        MarketChangeRecord{"pet_cat", 7002, kSteamId, 1700000200},
    };

    ::CosmeticService::ReconcileMarketRequest request;
    request.set_steam_id(kSteamId);
    request.set_window_start(1700000000);
    request.set_window_end(1700003600);
    ::CosmeticService::ReconcileMarketResponse response;
    grpc::ClientContext context;
    AsInternal(context, "AdminTool");
    ASSERT_TRUE(stub_->ReconcileMarket(&context, request, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.changed_count(), 2U);
    ASSERT_EQ(response.changes_size(), 2);
    EXPECT_EQ(response.changes(0).steam_item_id(), 7001U);
    EXPECT_EQ(response.changes(0).owner_steam_id(), kOtherSteamId);

    ::CosmeticService::ReconcileMarketResponse replay;
    grpc::ClientContext replay_context;
    AsInternal(replay_context, "AdminTool");
    ASSERT_TRUE(stub_->ReconcileMarket(&replay_context, request, &replay).ok());
    EXPECT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(replay.changed_count(), 0U);
    EXPECT_EQ(replay.changes_size(), 0);
}

TEST_F(CosmeticServiceTest, ReconcileMarketRejectsInvalidWindow)
{
    gateway_->available = true;
    ::CosmeticService::ReconcileMarketRequest request;
    request.set_steam_id(kSteamId);
    request.set_window_start(1700003600);
    request.set_window_end(1700003600);
    ::CosmeticService::ReconcileMarketResponse response;
    grpc::ClientContext context;
    AsInternal(context, "AdminTool");
    ASSERT_TRUE(stub_->ReconcileMarket(&context, request, &response).ok());
    EXPECT_EQ(response.error_code(), ErrorCode::INVALID_PARAMETER);
}

TEST_F(CosmeticServiceTest, RegrantAfterRevokeCreatesNewOwnedRow)
{
    ::CosmeticService::GrantCosmeticResponse first;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-1", &first).ok());
    ::CosmeticService::RevokeCosmeticResponse revoked;
    ASSERT_TRUE(Revoke(kSteamId, first.grant_id(), "key-revoke", &revoked).ok());
    ASSERT_TRUE(revoked.revoked());

    ::CosmeticService::GrantCosmeticResponse second;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "key-2", &second).ok());
    EXPECT_EQ(second.error_code(), ErrorCode::SUCCESS);
    EXPECT_FALSE(second.replayed());
    EXPECT_NE(second.grant_id(), first.grant_id());

    const auto inventory = Inventory(kSteamId);
    EXPECT_EQ(inventory.total(), 2U);
    int owned = 0;
    int revoked_count = 0;
    for (const auto& item : inventory.items())
    {
        if (item.state() == ::CosmeticService::COSMETIC_STATE_OWNED)
        {
            ++owned;
        }
        else if (item.state() == ::CosmeticService::COSMETIC_STATE_REVOKED)
        {
            ++revoked_count;
        }
    }
    EXPECT_EQ(owned, 1);
    EXPECT_EQ(revoked_count, 1);
}

// C-1：退款单号 (steam_id, external_ref) 幂等，换 idempotency_key 也不能撤第二笔
TEST_F(CosmeticServiceTest, ApplyRefundIsIdempotentPerExternalRef)
{
    gateway_->available = true;
    gateway_->next_item_id = 6001;
    ::CosmeticService::GrantCosmeticResponse first_grant;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "grant-1", &first_grant).ok());
    ASSERT_EQ(first_grant.steam_item_id(), 6001U);

    gateway_->next_item_id = 6002;
    ::CosmeticService::GrantCosmeticResponse second_grant;
    ASSERT_TRUE(Grant(kSteamId, "pet_cat", "grant-2", &second_grant).ok());
    ASSERT_EQ(second_grant.steam_item_id(), 6002U);

    ::CosmeticService::ApplyRefundResponse first_refund;
    ASSERT_TRUE(Refund(kSteamId, "refund-1", "refund-key-a", &first_refund).ok());
    ASSERT_EQ(first_refund.error_code(), ErrorCode::SUCCESS);
    ASSERT_FALSE(first_refund.replayed());
    ASSERT_FALSE(first_refund.grant_id().empty());

    // 同一张退款单换 key：返回首次结果，不产生第二笔撤销
    ::CosmeticService::ApplyRefundResponse replay;
    ASSERT_TRUE(Refund(kSteamId, "refund-1", "refund-key-b", &replay).ok());
    EXPECT_EQ(replay.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(replay.replayed());
    EXPECT_EQ(replay.grant_id(), first_refund.grant_id());

    const auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.total(), 2U);
    int owned = 0;
    int revoked_count = 0;
    for (const auto& item : inventory.items())
    {
        if (item.state() == ::CosmeticService::COSMETIC_STATE_OWNED)
        {
            ++owned;
        }
        else if (item.state() == ::CosmeticService::COSMETIC_STATE_REVOKED)
        {
            ++revoked_count;
        }
    }
    EXPECT_EQ(revoked_count, 1);
    EXPECT_EQ(owned, 1);
}

// C-2：退款路径同样先撤 Steam 物品，失败返回 -7 且本地保持 OWNED
TEST_F(CosmeticServiceTest, ApplyRefundKeepsOwnedWhenSteamRemoveFails)
{
    gateway_->available = true;
    gateway_->next_item_id = 7001;
    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "grant-1", &granted).ok());
    ASSERT_EQ(granted.steam_item_id(), 7001U);

    gateway_->remove_fails = true;
    ::CosmeticService::ApplyRefundResponse failed;
    ASSERT_TRUE(Refund(kSteamId, "refund-2", "refund-key-a", &failed).ok());
    EXPECT_EQ(failed.error_code(), ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_FALSE(failed.replayed());

    auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_OWNED);

    // 撤物恢复后同一退款单可正常完成（失败没有落状态，也没有占用退款单号）
    gateway_->remove_fails = false;
    ::CosmeticService::ApplyRefundResponse retried;
    ASSERT_TRUE(Refund(kSteamId, "refund-2", "refund-key-b", &retried).ok());
    EXPECT_EQ(retried.error_code(), ErrorCode::SUCCESS);
    EXPECT_FALSE(retried.replayed());
    inventory = Inventory(kSteamId);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_REVOKED);
}

// C-3：internal_token 为空时 fail closed，写 RPC 一律 CALLER_NOT_ALLOWED，只读仍可用
TEST_F(CosmeticServiceTest, EmptyInternalTokenRejectsWriteCalls)
{
    auto strict_repository = std::make_shared<InMemoryCosmeticRepository>();
    auto strict_gateway = std::make_shared<FakeSteamInventoryGateway>();
    CosmeticServiceImpl strict_service(strict_repository, catalog_, strict_gateway, "");

    grpc::ServerBuilder builder;
    builder.RegisterService(&strict_service);
    int port = 0;
    builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
    auto strict_server = builder.BuildAndStart();
    ASSERT_NE(strict_server, nullptr);
    ASSERT_NE(port, 0);

    auto channel = grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                       grpc::InsecureChannelCredentials());
    auto stub = ::CosmeticService::CosmeticService::NewStub(channel);

    // 只读不受影响
    ::CosmeticService::GetCosmeticCatalogRequest catalog_request;
    ::CosmeticService::GetCosmeticCatalogResponse catalog_response;
    grpc::ClientContext catalog_context;
    ASSERT_TRUE(stub->GetCosmeticCatalog(&catalog_context, catalog_request, &catalog_response).ok());
    EXPECT_EQ(catalog_response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(catalog_response.entries_size(), 2);

    // 只带 caller、不带 token 的写调用被拒绝（即便 caller 在白名单内）
    ::CosmeticService::GrantCosmeticRequest request;
    request.set_steam_id(kSteamId);
    request.set_cosmetic_id("skin_knight");
    request.set_idempotency_key("key-1");
    ::CosmeticService::GrantCosmeticResponse response;
    grpc::ClientContext context;
    context.AddMetadata(CosmeticCallGuard::kCallerMetadata, "TowerClimbService");
    const grpc::Status status = stub->GrantCosmetic(&context, request, &response);
    EXPECT_FALSE(status.ok());
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
    EXPECT_EQ(status.error_message(), CosmeticCallGuard::kRejectedReason);
    EXPECT_EQ(strict_repository->FindAction("key-1").has_value(), false);

    strict_server->Shutdown();
}

// 补发任务：网关未配置时返回 -7，不扫描、不写任何回填
TEST_F(CosmeticServiceTest, BackfillRequiresSteamGateway)
{
    const std::string grant_id = SeedPendingGrant("skin_knight", "bg-1");

    const auto report = RunSteamItemBackfill(*repository_, *gateway_);
    EXPECT_EQ(report.error_code, ErrorCode::SERVICE_UNAVAILABLE);
    EXPECT_EQ(report.scanned, 0U);
    EXPECT_EQ(gateway_->add_attempts, 0);

    const auto row = repository_->FindInventory(kSteamId, grant_id);
    ASSERT_TRUE(row.has_value());
    EXPECT_EQ(row->steam_item_id, 0U);
    EXPECT_EQ(row->backfill_attempts, 0U);
    EXPECT_TRUE(row->last_backfill_error.empty());
}

// 补发成功：回填 steam_item_id 并持久化，重复执行不重复补发
TEST_F(CosmeticServiceTest, BackfillFillsSteamItemIdOnce)
{
    gateway_->available = true;
    gateway_->next_item_id = 9001;
    const std::string grant_id = SeedPendingGrant("skin_knight", "bg-2");

    const auto first = RunSteamItemBackfill(*repository_, *gateway_);
    EXPECT_EQ(first.error_code, ErrorCode::SUCCESS);
    EXPECT_EQ(first.scanned, 1U);
    EXPECT_EQ(first.backfilled, 1U);
    EXPECT_EQ(first.failed, 0U);
    EXPECT_EQ(gateway_->add_calls, 1);

    const auto row = repository_->FindInventory(kSteamId, grant_id);
    ASSERT_TRUE(row.has_value());
    EXPECT_EQ(row->steam_item_id, 9001U);
    EXPECT_EQ(row->backfill_attempts, 1U);
    EXPECT_GT(row->last_backfill_at, 0U);
    EXPECT_TRUE(row->last_backfill_error.empty());

    // 第二次执行：该行不再是 pending，不会再次调 Steam
    const auto second = RunSteamItemBackfill(*repository_, *gateway_);
    EXPECT_EQ(second.error_code, ErrorCode::SUCCESS);
    EXPECT_EQ(second.scanned, 0U);
    EXPECT_EQ(second.backfilled, 0U);
    EXPECT_EQ(gateway_->add_calls, 1);
}

// 单条失败不中断整批，失败原因留在库存行上可查
TEST_F(CosmeticServiceTest, BackfillContinuesAfterSingleFailure)
{
    gateway_->available = true;
    gateway_->next_item_id = 9002;
    const std::string failed_grant = SeedPendingGrant("skin_knight", "bg-3a");
    const std::string ok_grant = SeedPendingGrant("pet_cat", "bg-3b");
    gateway_->fail_cosmetic_ids.insert("skin_knight");

    const auto report = RunSteamItemBackfill(*repository_, *gateway_);
    EXPECT_EQ(report.error_code, ErrorCode::SUCCESS);
    EXPECT_EQ(report.scanned, 2U);
    EXPECT_EQ(report.failed, 1U);
    EXPECT_EQ(report.backfilled, 1U);

    const auto failed_row = repository_->FindInventory(kSteamId, failed_grant);
    ASSERT_TRUE(failed_row.has_value());
    EXPECT_EQ(failed_row->steam_item_id, 0U);
    EXPECT_EQ(failed_row->backfill_attempts, 1U);
    EXPECT_FALSE(failed_row->last_backfill_error.empty());

    const auto ok_row = repository_->FindInventory(kSteamId, ok_grant);
    ASSERT_TRUE(ok_row.has_value());
    EXPECT_EQ(ok_row->steam_item_id, 9002U);
}

// 补发后回填的 steam_item_id 能真正参与撤物：退款会调用 Steam RemoveItem
TEST_F(CosmeticServiceTest, RefundAfterBackfillRemovesSteamItem)
{
    ::CosmeticService::GrantCosmeticResponse granted;
    ASSERT_TRUE(Grant(kSteamId, "skin_knight", "grant-backfill", &granted).ok());
    ASSERT_EQ(granted.error_code(), ErrorCode::SUCCESS);
    ASSERT_EQ(granted.steam_item_id(), 0U);  // 发放时网关不可用

    gateway_->available = true;
    gateway_->next_item_id = 9003;
    const auto report = RunSteamItemBackfill(*repository_, *gateway_);
    ASSERT_EQ(report.error_code, ErrorCode::SUCCESS);
    ASSERT_EQ(report.backfilled, 1U);

    const auto backed = repository_->FindInventory(kSteamId, granted.grant_id());
    ASSERT_TRUE(backed.has_value());
    ASSERT_EQ(backed->steam_item_id, 9003U);

    ::CosmeticService::ApplyRefundResponse refund;
    ASSERT_TRUE(Refund(kSteamId, "refund-after-backfill", "refund-key", &refund).ok());
    EXPECT_EQ(refund.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(refund.state(), ::CosmeticService::COSMETIC_STATE_REVOKED);
    ASSERT_EQ(gateway_->removed_item_ids.size(), 1U);
    EXPECT_EQ(gateway_->removed_item_ids[0], 9003U);

    const auto inventory = Inventory(kSteamId);
    ASSERT_EQ(inventory.items_size(), 1);
    EXPECT_EQ(inventory.items(0).state(), ::CosmeticService::COSMETIC_STATE_REVOKED);
}


