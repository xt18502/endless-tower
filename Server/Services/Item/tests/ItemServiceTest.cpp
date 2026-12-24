#include <gtest/gtest.h>

#include "InMemoryItemRepository.h"
#include "ItemCallGuard.h"
#include "ItemServiceImpl.h"
#include "ItemSigner.h"
#include "TowerGateCatalog.h"
#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <atomic>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
constexpr uint64_t kSteamId = 76561198000000001ULL;
constexpr const char* kInternalToken = "test-internal-token";
constexpr const char* kTowerId = "T_FROST_01";
constexpr uint32_t kTowerGateId = 1;

class ItemServiceTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        repository_ = std::make_shared<InMemoryItemRepository>();
        gate_catalog_ = std::make_shared<const TowerGateCatalog>(
            std::unordered_map<std::string, uint32_t>{{kTowerId, kTowerGateId}});
        service_ = std::make_unique<ItemServiceImpl>(repository_, kInternalToken, gate_catalog_);

        grpc::ServerBuilder builder;
        builder.RegisterService(service_.get());
        int port = 0;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        server_ = builder.BuildAndStart();
        ASSERT_NE(server_, nullptr);
        ASSERT_NE(port, 0);

        channel_ = grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                       grpc::InsecureChannelCredentials());
        stub_ = ::ItemService::ItemService::NewStub(channel_);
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
                           const std::string& caller = "TowerClimbService")
    {
        context.AddMetadata(ItemCallGuard::kCallerMetadata, caller);
        context.AddMetadata(ItemCallGuard::kTokenMetadata, kInternalToken);
    }

    static std::vector<::ItemService::RunDrop> MakeDrops(const std::string& run_id, uint32_t count)
    {
        std::vector<::ItemService::RunDrop> drops;
        for (uint32_t i = 0; i < count; ++i)
        {
            ::ItemService::RunDrop drop;
            drop.set_drop_uid(run_id + "-drop-" + std::to_string(i));
            drop.set_item_id(1001 + i);
            drop.set_count(1 + i);
            drop.set_bound(false);
            drops.push_back(drop);
        }
        return drops;
    }

    static std::string ComputeSha(const std::string& run_id,
                                  const std::vector<::ItemService::RunDrop>& drops)
    {
        std::vector<RunDropInput> inputs;
        inputs.reserve(drops.size());
        for (const auto& drop : drops)
        {
            inputs.push_back(RunDropInput{drop.drop_uid(), drop.item_id(), drop.count(), drop.bound()});
        }
        return ItemSigner::ComputeSnapshotSha(kSteamId, run_id, inputs);
    }

    ::ItemService::CommitRunDropsResponse CommitRun(const std::string& run_id,
                                                    const std::string& idempotency_key,
                                                    const std::vector<::ItemService::RunDrop>& drops,
                                                    grpc::Status& status, bool internal = true,
                                                    const std::string& forced_sha = "")
    {
        ::ItemService::CommitRunDropsRequest request;
        request.set_steam_id(kSteamId);
        request.set_run_id(run_id);
        request.set_idempotency_key(idempotency_key);
        for (const auto& drop : drops)
        {
            *request.add_drops() = drop;
        }
        request.set_snapshot_sha(forced_sha.empty() ? ComputeSha(run_id, drops) : forced_sha);

        ::ItemService::CommitRunDropsResponse response;
        grpc::ClientContext context;
        if (internal)
        {
            AsInternal(context);
        }
        status = stub_->CommitRunDrops(&context, request, &response);
        return response;
    }

    uint32_t InventorySize()
    {
        ::ItemService::GetInventoryRequest request;
        request.set_steam_id(kSteamId);
        ::ItemService::GetInventoryResponse response;
        grpc::ClientContext context;
        stub_->GetInventory(&context, request, &response);
        return response.total();
    }

    std::vector<::ItemService::ItemInstance> Inventory()
    {
        ::ItemService::GetInventoryRequest request;
        request.set_steam_id(kSteamId);
        ::ItemService::GetInventoryResponse response;
        grpc::ClientContext context;
        stub_->GetInventory(&context, request, &response);
        return {response.items().begin(), response.items().end()};
    }

    std::shared_ptr<InMemoryItemRepository> repository_;
    std::shared_ptr<const TowerGateCatalog> gate_catalog_;
    std::unique_ptr<ItemServiceImpl> service_;
    std::unique_ptr<grpc::Server> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<::ItemService::ItemService::Stub> stub_;
};
}

// P0 契约：11 个 RPC 均不得返回 UNIMPLEMENTED
TEST_F(ItemServiceTest, P0ContractHasNoUnimplementedRpc)
{
    {
        ::ItemService::GetInventoryRequest request;
        request.set_steam_id(kSteamId);
        ::ItemService::GetInventoryResponse response;
        grpc::ClientContext context;
        auto status = stub_->GetInventory(&context, request, &response);
        EXPECT_EQ(status.error_code(), grpc::StatusCode::OK);
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }
    {
        ::ItemService::GetItemInfoRequest request;
        request.set_item_id(1001);
        ::ItemService::GetItemInfoResponse response;
        grpc::ClientContext context;
        auto status = stub_->GetItemInfo(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
        EXPECT_EQ(response.name(), "Tower Shard");
    }
    {
        ::ItemService::GetItemInstanceRequest request;
        request.set_steam_id(kSteamId);
        request.set_instance_id("missing-instance");
        ::ItemService::GetItemInstanceResponse response;
        grpc::ClientContext context;
        auto status = stub_->GetItemInstance(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    }
    {
        ::ItemService::GetLoadoutRequest request;
        request.set_steam_id(kSteamId);
        ::ItemService::GetLoadoutResponse response;
        grpc::ClientContext context;
        auto status = stub_->GetLoadout(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }
    {
        ::ItemService::GetLootSnapshotRequest request;
        request.set_steam_id(kSteamId);
        request.set_run_id("no-such-run");
        ::ItemService::GetLootSnapshotResponse response;
        grpc::ClientContext context;
        auto status = stub_->GetLootSnapshot(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    }
    {
        ::ItemService::GetItemLedgerRequest request;
        request.set_steam_id(kSteamId);
        ::ItemService::GetItemLedgerResponse response;
        grpc::ClientContext context;
        auto status = stub_->GetItemLedger(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }
    {
        grpc::Status status;
        auto response = CommitRun("contract-run", "contract-key", MakeDrops("contract-run", 1), status);
        EXPECT_TRUE(status.ok());
        EXPECT_NE(status.error_code(), grpc::StatusCode::UNIMPLEMENTED);
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }
    {
        ::ItemService::RollbackRunDropsRequest request;
        request.set_steam_id(kSteamId);
        request.set_run_id("contract-run");
        request.set_idempotency_key("contract-rollback");
        ::ItemService::RollbackRunDropsResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        auto status = stub_->RollbackRunDrops(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }
    {
        ::ItemService::EquipItemRequest request;
        request.set_steam_id(kSteamId);
        request.set_instance_id("missing-instance");
        request.set_slot_index(0);
        request.set_expected_version(1);
        ::ItemService::EquipItemResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        auto status = stub_->EquipItem(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    }
    {
        ::ItemService::UnequipItemRequest request;
        request.set_steam_id(kSteamId);
        request.set_instance_id("missing-instance");
        request.set_expected_version(1);
        ::ItemService::UnequipItemResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        auto status = stub_->UnequipItem(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    }
    {
        ::ItemService::GrantByMailRequest request;
        request.set_steam_id(kSteamId);
        request.set_mail_id("mail-contract");
        request.set_idempotency_key("mail-contract-key");
        auto* item = request.add_items();
        item->set_item_id(1001);
        item->set_count(1);
        ::ItemService::GrantByMailResponse response;
        grpc::ClientContext context;
        AsInternal(context, "SeasonService");
        auto status = stub_->GrantByMail(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }
    {
        ::ItemService::AdminGrantItemRequest request;
        request.set_steam_id(kSteamId);
        request.set_item_id(1002);
        request.set_count(1);
        request.set_idempotency_key("admin-grant-contract");
        ::ItemService::AdminGrantItemResponse response;
        grpc::ClientContext context;
        AsInternal(context, "AdminTool");
        auto status = stub_->AdminGrantItem(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }
    {
        ::ItemService::AdminRemoveItemRequest request;
        request.set_steam_id(kSteamId);
        request.set_instance_id("missing-instance");
        request.set_idempotency_key("admin-remove-contract");
        ::ItemService::AdminRemoveItemResponse response;
        grpc::ClientContext context;
        AsInternal(context, "AdminTool");
        auto status = stub_->AdminRemoveItem(&context, request, &response);
        EXPECT_TRUE(status.ok());
        EXPECT_EQ(response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
    }
}

// 写接口必须拒绝客户端直连
TEST_F(ItemServiceTest, WriteRpcRejectsClientCaller)
{
    grpc::Status status;
    auto response = CommitRun("auth-run", "auth-key", MakeDrops("auth-run", 1), status, false);
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
    EXPECT_EQ(status.error_message(), ItemCallGuard::kRejectedReason);
    EXPECT_EQ(response.error_code(), 0);
    EXPECT_EQ(InventorySize(), 0u);

    ::ItemService::GrantByMailRequest mail;
    mail.set_steam_id(kSteamId);
    mail.set_mail_id("auth-mail");
    mail.set_idempotency_key("auth-mail-key");
    auto* item = mail.add_items();
    item->set_item_id(1001);
    item->set_count(1);
    ::ItemService::GrantByMailResponse mail_response;
    grpc::ClientContext mail_context;
    auto mail_status = stub_->GrantByMail(&mail_context, mail, &mail_response);
    EXPECT_EQ(mail_status.error_code(), grpc::StatusCode::PERMISSION_DENIED);

    // 读接口允许客户端直接访问
    ::ItemService::GetInventoryRequest inventory_request;
    inventory_request.set_steam_id(kSteamId);
    ::ItemService::GetInventoryResponse inventory_response;
    grpc::ClientContext inventory_context;
    auto inventory_status = stub_->GetInventory(&inventory_context, inventory_request, &inventory_response);
    EXPECT_TRUE(inventory_status.ok());
}

TEST_F(ItemServiceTest, WriteRpcRejectsUnknownCallerAndBadToken)
{
    ::ItemService::AdminGrantItemRequest request;
    request.set_steam_id(kSteamId);
    request.set_item_id(1001);
    request.set_count(1);
    request.set_idempotency_key("unknown-caller");

    ::ItemService::AdminGrantItemResponse response;
    grpc::ClientContext context;
    context.AddMetadata(ItemCallGuard::kCallerMetadata, "RogueClient");
    context.AddMetadata(ItemCallGuard::kTokenMetadata, kInternalToken);
    auto status = stub_->AdminGrantItem(&context, request, &response);
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);

    grpc::ClientContext bad_token_context;
    bad_token_context.AddMetadata(ItemCallGuard::kCallerMetadata, "AdminTool");
    bad_token_context.AddMetadata(ItemCallGuard::kTokenMetadata, "wrong-token");
    auto bad_token_status = stub_->AdminGrantItem(&bad_token_context, request, &response);
    EXPECT_EQ(bad_token_status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
}

// snapshot_sha 硬门槛
TEST_F(ItemServiceTest, CommitRejectsSnapshotMismatch)
{
    grpc::Status status;
    auto response = CommitRun("sha-run", "sha-key", MakeDrops("sha-run", 2), status, true,
                              "0000000000000000000000000000000000000000000000000000000000000000");
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SNAPSHOT_MISMATCH);
    EXPECT_EQ(InventorySize(), 0u);
    EXPECT_EQ(response.granted_instance_ids_size(), 0);
}

// 幂等：同一 idempotency_key 重放不产生新实例
TEST_F(ItemServiceTest, CommitIsIdempotentByKey)
{
    grpc::Status first_status;
    auto first = CommitRun("idem-run", "idem-key", MakeDrops("idem-run", 3), first_status);
    ASSERT_TRUE(first_status.ok());
    ASSERT_EQ(first.error_code(), ErrorCode::SUCCESS);
    ASSERT_FALSE(first.replayed());

    const uint32_t size_after_first = InventorySize();
    EXPECT_EQ(size_after_first, 3u);

    grpc::Status second_status;
    auto second = CommitRun("idem-run", "idem-key", MakeDrops("idem-run", 3), second_status);
    ASSERT_TRUE(second_status.ok());
    EXPECT_EQ(second.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(second.replayed());
    EXPECT_EQ(second.result_sig(), first.result_sig());
    EXPECT_EQ(InventorySize(), size_after_first);
}

// 同一 drop_uid 不重复入库
TEST_F(ItemServiceTest, CommitRejectsDuplicateDropUid)
{
    grpc::Status first_status;
    auto first = CommitRun("dup-run-1", "dup-key-1", MakeDrops("dup-run-1", 2), first_status);
    ASSERT_EQ(first.error_code(), ErrorCode::SUCCESS);

    std::vector<::ItemService::RunDrop> reused = MakeDrops("dup-run-1", 2);
    grpc::Status second_status;
    auto second = CommitRun("dup-run-2", "dup-key-2", reused, second_status);
    EXPECT_TRUE(second_status.ok());
    EXPECT_EQ(second.error_code(), ErrorCode::DUPLICATE_DROP);
    EXPECT_EQ(InventorySize(), 2u);

    // 同一请求内重复 drop_uid 也拒绝
    auto duplicated = MakeDrops("dup-run-3", 1);
    duplicated.push_back(duplicated.front());
    grpc::Status third_status;
    auto third = CommitRun("dup-run-3", "dup-key-3", duplicated, third_status);
    EXPECT_EQ(third.error_code(), ErrorCode::DUPLICATE_DROP);
    EXPECT_EQ(InventorySize(), 2u);
}

// 装备乐观锁
TEST_F(ItemServiceTest, EquipUsesOptimisticVersion)
{
    grpc::Status commit_status;
    ASSERT_EQ(CommitRun("equip-run", "equip-key", MakeDrops("equip-run", 1), commit_status).error_code(),
              ErrorCode::SUCCESS);

    const auto items = Inventory();
    ASSERT_EQ(items.size(), 1u);
    const std::string instance_id = items[0].instance_id();
    ASSERT_EQ(items[0].version(), 1u);

    ::ItemService::EquipItemRequest equip;
    equip.set_steam_id(kSteamId);
    equip.set_instance_id(instance_id);
    equip.set_slot_index(2);
    equip.set_expected_version(1);
    ::ItemService::EquipItemResponse equip_response;
    grpc::ClientContext equip_context;
    AsInternal(equip_context);
    auto equip_status = stub_->EquipItem(&equip_context, equip, &equip_response);
    ASSERT_TRUE(equip_status.ok());
    ASSERT_EQ(equip_response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(equip_response.item().slot_index(), 2);
    EXPECT_EQ(equip_response.item().version(), 2u);

    // 过期版本再次装备必须冲突
    ::ItemService::EquipItemRequest stale = equip;
    ::ItemService::EquipItemResponse stale_response;
    grpc::ClientContext stale_context;
    AsInternal(stale_context);
    auto stale_status = stub_->EquipItem(&stale_context, stale, &stale_response);
    EXPECT_TRUE(stale_status.ok());
    EXPECT_EQ(stale_response.error_code(), ErrorCode::VERSION_CONFLICT);

    ::ItemService::GetLoadoutRequest loadout;
    loadout.set_steam_id(kSteamId);
    ::ItemService::GetLoadoutResponse loadout_response;
    grpc::ClientContext loadout_context;
    stub_->GetLoadout(&loadout_context, loadout, &loadout_response);
    ASSERT_EQ(loadout_response.slots_size(), 1);
    EXPECT_EQ(loadout_response.slots(0).instance_id(), instance_id);
    EXPECT_EQ(loadout_response.slots(0).slot_index(), 2u);
}

TEST_F(ItemServiceTest, ConcurrentEquipOnlyOneWins)
{
    grpc::Status commit_status;
    ASSERT_EQ(CommitRun("race-run", "race-key", MakeDrops("race-run", 1), commit_status).error_code(),
              ErrorCode::SUCCESS);
    const auto items = Inventory();
    ASSERT_EQ(items.size(), 1u);
    const std::string instance_id = items[0].instance_id();

    constexpr int kThreads = 8;
    std::atomic<int> success_count{0};
    std::atomic<int> conflict_count{0};
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i)
    {
        threads.emplace_back([this, instance_id, i, &success_count, &conflict_count]() {
            ::ItemService::EquipItemRequest request;
            request.set_steam_id(kSteamId);
            request.set_instance_id(instance_id);
            request.set_slot_index(static_cast<uint32_t>(i % 6));
            request.set_expected_version(1);

            ::ItemService::EquipItemResponse response;
            grpc::ClientContext context;
            AsInternal(context);
            auto status = stub_->EquipItem(&context, request, &response);
            if (status.ok() && response.error_code() == ErrorCode::SUCCESS)
            {
                ++success_count;
            }
            else if (status.ok() && response.error_code() == ErrorCode::VERSION_CONFLICT)
            {
                ++conflict_count;
            }
        });
    }

    for (auto& thread : threads)
    {
        thread.join();
    }

    EXPECT_EQ(success_count.load(), 1);
    EXPECT_EQ(conflict_count.load(), kThreads - 1);
}

// 回滚：移除实例、写补偿流水、重复回滚不重复扣减
TEST_F(ItemServiceTest, RollbackRunRemovesItemsIdempotently)
{
    grpc::Status commit_status;
    ASSERT_EQ(CommitRun("rollback-run", "rollback-commit", MakeDrops("rollback-run", 2), commit_status)
                  .error_code(),
              ErrorCode::SUCCESS);
    ASSERT_EQ(InventorySize(), 2u);

    ::ItemService::RollbackRunDropsRequest rollback;
    rollback.set_steam_id(kSteamId);
    rollback.set_run_id("rollback-run");
    rollback.set_reason("run_failed");
    rollback.set_idempotency_key("rollback-key");

    ::ItemService::RollbackRunDropsResponse rollback_response;
    grpc::ClientContext rollback_context;
    AsInternal(rollback_context);
    auto rollback_status = stub_->RollbackRunDrops(&rollback_context, rollback, &rollback_response);
    ASSERT_TRUE(rollback_status.ok());
    ASSERT_EQ(rollback_response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(rollback_response.removed_instance_count(), 2u);
    EXPECT_EQ(InventorySize(), 0u);

    ::ItemService::RollbackRunDropsResponse replay_response;
    grpc::ClientContext replay_context;
    AsInternal(replay_context);
    stub_->RollbackRunDrops(&replay_context, rollback, &replay_response);
    EXPECT_TRUE(replay_response.replayed());
    EXPECT_EQ(InventorySize(), 0u);

    ::ItemService::GetItemLedgerRequest ledger;
    ledger.set_steam_id(kSteamId);
    ::ItemService::GetItemLedgerResponse ledger_response;
    grpc::ClientContext ledger_context;
    stub_->GetItemLedger(&ledger_context, ledger, &ledger_response);

    int negative_entries = 0;
    for (const auto& entry : ledger_response.entries())
    {
        if (entry.reason() == "run_rollback" && entry.delta() < 0)
        {
            ++negative_entries;
        }
    }
    EXPECT_EQ(negative_entries, 2);
}

// 邮件补发幂等：同一 mail_id 不得重复发放
TEST_F(ItemServiceTest, GrantByMailIsIdempotentPerMail)
{
    ::ItemService::GrantByMailRequest request;
    request.set_steam_id(kSteamId);
    request.set_mail_id("mail-001");
    request.set_idempotency_key("mail-key-1");
    auto* item = request.add_items();
    item->set_item_id(1004);
    item->set_count(5);

    ::ItemService::GrantByMailResponse response;
    grpc::ClientContext context;
    AsInternal(context, "SeasonService");
    auto status = stub_->GrantByMail(&context, request, &response);
    ASSERT_TRUE(status.ok());
    ASSERT_EQ(response.error_code(), ErrorCode::SUCCESS);
    EXPECT_EQ(response.mail_id(), std::string("mail-001"));
    EXPECT_EQ(response.attachment_count(), 1u);
    EXPECT_EQ(response.granted_instance_ids_size(), 0);
    // 改为建邮件后不直接入包
    EXPECT_EQ(InventorySize(), 0u);

    ::ItemService::GrantByMailRequest duplicate = request;
    duplicate.set_idempotency_key("mail-key-2");
    ::ItemService::GrantByMailResponse duplicate_response;
    grpc::ClientContext duplicate_context;
    AsInternal(duplicate_context, "SeasonService");
    stub_->GrantByMail(&duplicate_context, duplicate, &duplicate_response);
    EXPECT_EQ(duplicate_response.error_code(), ErrorCode::SUCCESS);
    EXPECT_TRUE(duplicate_response.replayed());
    EXPECT_EQ(duplicate_response.mail_id(), std::string("mail-001"));
    EXPECT_EQ(InventorySize(), 0u);

    ::ItemService::GetMailboxRequest mailbox_request;
    mailbox_request.set_steam_id(kSteamId);
    ::ItemService::GetMailboxResponse mailbox_response;
    grpc::ClientContext mailbox_context;
    stub_->GetMailbox(&mailbox_context, mailbox_request, &mailbox_response);
    EXPECT_EQ(mailbox_response.total(), 1u);
}

TEST_F(ItemServiceTest, GrantByMailCreatesMailThenClaimGrantsItems)
{
    ::ItemService::GrantByMailRequest request;
    request.set_steam_id(kSteamId);
    request.set_mail_id("mail-grant-2");
    request.set_idempotency_key("mail-key-3");
    auto* consumable = request.add_items();
    consumable->set_item_id(1001);
    consumable->set_count(2);
    auto* material = request.add_items();
    material->set_item_id(1003);
    material->set_count(1200);

    ::ItemService::GrantByMailResponse response;
    grpc::ClientContext context;
    AsInternal(context, "SeasonService");
    stub_->GrantByMail(&context, request, &response);
    ASSERT_EQ(response.error_code(), 0);
    EXPECT_EQ(response.attachment_count(), 2u);
    EXPECT_EQ(InventorySize(), 0u);

    ::ItemService::ClaimMailRequest claim;
    claim.set_steam_id(kSteamId);
    claim.set_mail_id("mail-grant-2");
    claim.set_idempotency_key("mail-key-4");
    ::ItemService::ClaimMailResponse claim_response;
    grpc::ClientContext claim_context;
    AsInternal(claim_context);
    stub_->ClaimMail(&claim_context, claim, &claim_response);
    EXPECT_EQ(claim_response.error_code(), 0);
    EXPECT_EQ(claim_response.total_item_count(), 1202u);

    ::ItemService::GetInventoryRequest inventory_request;
    inventory_request.set_steam_id(kSteamId);
    ::ItemService::GetInventoryResponse inventory;
    grpc::ClientContext inventory_context;
    stub_->GetInventory(&inventory_context, inventory_request, &inventory);
    // 1 个消耗品实例 + 材料 999/201 两堆 = 3
    EXPECT_EQ(inventory.total(), 3);
}

// 故障注入：事务中途失败不得留下半成品
TEST_F(ItemServiceTest, CommitFaultInjectionLeavesNoPartialData)
{
    repository_->InjectFault(FaultPoint::CommitAfterFirstInsert);

    grpc::Status status;
    auto response = CommitRun("fault-run", "fault-key", MakeDrops("fault-run", 3), status);
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::FAILED);
    EXPECT_EQ(InventorySize(), 0u);

    ::ItemService::GetLootSnapshotRequest snapshot_request;
    snapshot_request.set_steam_id(kSteamId);
    snapshot_request.set_run_id("fault-run");
    ::ItemService::GetLootSnapshotResponse snapshot_response;
    grpc::ClientContext snapshot_context;
    stub_->GetLootSnapshot(&snapshot_context, snapshot_request, &snapshot_response);
    EXPECT_EQ(snapshot_response.error_code(), ErrorCode::RESOURCE_NOT_FOUND);
}

// 并发提交多场 run：互不干扰、总量正确
TEST_F(ItemServiceTest, ConcurrentCommitsKeepTotalsConsistent)
{
    constexpr int kRuns = 8;
    std::atomic<int> success_count{0};
    std::vector<std::thread> threads;

    for (int i = 0; i < kRuns; ++i)
    {
        threads.emplace_back([this, i, &success_count]() {
            const std::string run_id = "parallel-run-" + std::to_string(i);
            grpc::Status status;
            auto response = CommitRun(run_id, "parallel-key-" + std::to_string(i),
                                      MakeDrops(run_id, 2), status);
            if (status.ok() && response.error_code() == ErrorCode::SUCCESS)
            {
                ++success_count;
            }
        });
    }

    for (auto& thread : threads)
    {
        thread.join();
    }

    EXPECT_EQ(success_count.load(), kRuns);
    EXPECT_EQ(InventorySize(), static_cast<uint32_t>(kRuns * 2));
}

// ==================== V2 P0：ConsumeItems / 邮件 / 塔门 ====================

namespace
{
::ItemService::GetInventoryResponse FetchInventory(::ItemService::ItemService::Stub* stub,
                                                   uint64_t steam_id = kSteamId)
{
    ::ItemService::GetInventoryRequest request;
    request.set_steam_id(steam_id);
    ::ItemService::GetInventoryResponse response;
    grpc::ClientContext context;
    stub->GetInventory(&context, request, &response);
    return response;
}

MailRecord BuildMail(const std::string& mail_id, uint64_t steam_id, uint32_t item_id, uint32_t count,
                     uint32_t container, uint64_t expires_at = 0)
{
    MailRecord mail;
    mail.mail_id = mail_id;
    mail.steam_id = steam_id;
    mail.sender = "system";
    mail.title = "test mail";
    mail.created_at = GetCurrentTimestamp();
    mail.expires_at = expires_at;
    MailAttachmentRecord attachment;
    attachment.attachment_id = mail_id + "-att";
    attachment.item_id = item_id;
    attachment.count = count;
    attachment.container = container;
    mail.attachments.push_back(attachment);
    return mail;
}
}

TEST_F(ItemServiceTest, ConsumeItemsDeductsAndReturnsSignature)
{
    grpc::Status status;
    CommitRun("consume-run", "consume-run-key", MakeDrops("consume-run", 1), status);
    const auto inventory = FetchInventory(stub_.get());
    ASSERT_EQ(inventory.total(), 1);

    ::ItemService::ConsumeItemsRequest request;
    request.set_steam_id(kSteamId);
    request.set_reason(::ItemService::CONSUME_REASON_OTHER);
    request.set_idempotency_key("consume-key-1");
    request.set_inventory_version(0);
    auto* entry = request.add_items();
    entry->set_instance_id(inventory.items(0).instance_id());
    entry->set_item_id(inventory.items(0).item_id());
    entry->set_count(1);

    ::ItemService::ConsumeItemsResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    status = stub_->ConsumeItems(&context, request, &response);
    ASSERT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), 0);
    EXPECT_FALSE(response.result_sig().empty());
    EXPECT_EQ(response.inventory_version(), 1u);

    const auto ledger = [&]() {
        ::ItemService::GetItemLedgerRequest ledger_request;
        ledger_request.set_steam_id(kSteamId);
        ::ItemService::GetItemLedgerResponse ledger_response;
        grpc::ClientContext ledger_context;
        stub_->GetItemLedger(&ledger_context, ledger_request, &ledger_response);
        return ledger_response;
    }();
    EXPECT_GE(ledger.total(), 2u);
    bool consume_ledger_found = false;
    for (const auto& entry : ledger.entries())
    {
        if (entry.reason() == "consume:other")
        {
            consume_ledger_found = true;
        }
    }
    EXPECT_TRUE(consume_ledger_found);
}

TEST_F(ItemServiceTest, ConsumeItemsPartialInsufficientRollsBackWholeRequest)
{
    grpc::Status status;
    CommitRun("consume-run2", "consume-run2-key", MakeDrops("consume-run2", 2), status);
    const auto inventory = FetchInventory(stub_.get());
    ASSERT_EQ(inventory.total(), 2);

    ::ItemService::ConsumeItemsRequest request;
    request.set_steam_id(kSteamId);
    request.set_reason(::ItemService::CONSUME_REASON_OTHER);
    request.set_idempotency_key("consume-key-2");
    auto* first = request.add_items();
    first->set_instance_id(inventory.items(0).instance_id());
    first->set_item_id(inventory.items(0).item_id());
    first->set_count(1);
    auto* second = request.add_items();
    second->set_instance_id(inventory.items(1).instance_id());
    second->set_item_id(inventory.items(1).item_id());
    second->set_count(9999);

    ::ItemService::ConsumeItemsResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    status = stub_->ConsumeItems(&context, request, &response);
    ASSERT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::ITEMS_INSUFFICIENT);

    const auto after = FetchInventory(stub_.get());
    EXPECT_EQ(after.total(), 2);
    EXPECT_EQ(after.items(0).count(), inventory.items(0).count());
}

TEST_F(ItemServiceTest, ConsumeItemsIdempotentReplayDoesNotDeductTwice)
{
    grpc::Status status;
    CommitRun("consume-run3", "consume-run3-key", MakeDrops("consume-run3", 2), status);
    const auto inventory = FetchInventory(stub_.get());
    ASSERT_EQ(inventory.total(), 2);
    std::string consumed_id;
    uint32_t original_count = 0;
    uint32_t consumed_item_id = 0;
    for (const auto& item : inventory.items())
    {
        if (item.count() == 2)
        {
            consumed_id = item.instance_id();
            original_count = item.count();
            consumed_item_id = item.item_id();
        }
    }
    ASSERT_FALSE(consumed_id.empty());

    auto consume = [&](const std::string& key) {
        ::ItemService::ConsumeItemsRequest request;
        request.set_steam_id(kSteamId);
        request.set_reason(::ItemService::CONSUME_REASON_OTHER);
        request.set_idempotency_key(key);
        auto* entry = request.add_items();
        entry->set_instance_id(consumed_id);
        entry->set_item_id(consumed_item_id);
        entry->set_count(1);
        ::ItemService::ConsumeItemsResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        stub_->ConsumeItems(&context, request, &response);
        return response;
    };

    const auto first = consume("consume-idem-key");
    const auto replay = consume("consume-idem-key");
    EXPECT_EQ(first.error_code(), 0);
    EXPECT_TRUE(replay.replayed());
    EXPECT_EQ(replay.result_sig(), first.result_sig());

    const auto after = FetchInventory(stub_.get());
    ASSERT_EQ(after.total(), 2);
    uint32_t consumed_count = 0;
    for (const auto& item : after.items())
    {
        if (item.instance_id() == consumed_id)
        {
            consumed_count = item.count();
        }
    }
    EXPECT_EQ(consumed_count, original_count - 1);
}

TEST_F(ItemServiceTest, ConsumeItemsVersionConflict)
{
    grpc::Status status;
    CommitRun("consume-run4", "consume-run4-key", MakeDrops("consume-run4", 1), status);
    const auto inventory = FetchInventory(stub_.get());

    ::ItemService::ConsumeItemsRequest request;
    request.set_steam_id(kSteamId);
    request.set_reason(::ItemService::CONSUME_REASON_OTHER);
    request.set_idempotency_key("consume-version-key");
    request.set_inventory_version(99);
    auto* entry = request.add_items();
    entry->set_instance_id(inventory.items(0).instance_id());
    entry->set_item_id(inventory.items(0).item_id());
    entry->set_count(1);

    ::ItemService::ConsumeItemsResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    stub_->ConsumeItems(&context, request, &response);
    EXPECT_EQ(response.error_code(), ErrorCode::VERSION_CONFLICT);
}

TEST_F(ItemServiceTest, ConsumeItemsReasonCallerBinding)
{
    grpc::Status status;
    CommitRun("consume-run5", "consume-run5-key", MakeDrops("consume-run5", 1), status);
    const auto inventory = FetchInventory(stub_.get());

    auto consume_as = [&](::ItemService::ConsumeReason reason, const std::string& caller) {
        ::ItemService::ConsumeItemsRequest request;
        request.set_steam_id(kSteamId);
        request.set_reason(reason);
        request.set_idempotency_key("consume-caller-" + caller + std::to_string(static_cast<int>(reason)));
        auto* entry = request.add_items();
        entry->set_instance_id(inventory.items(0).instance_id());
        entry->set_item_id(inventory.items(0).item_id());
        entry->set_count(1);
        ::ItemService::ConsumeItemsResponse response;
        grpc::ClientContext context;
        AsInternal(context, caller);
        auto call_status = stub_->ConsumeItems(&context, request, &response);
        return std::make_pair(call_status, response);
    };

    const auto denied = consume_as(::ItemService::CONSUME_REASON_BREAKTHROUGH, "TowerClimbService");
    EXPECT_EQ(denied.first.error_code(), grpc::StatusCode::PERMISSION_DENIED);

    const auto allowed = consume_as(::ItemService::CONSUME_REASON_VARIANT_UNLOCK, "SkillSystemService");
    EXPECT_TRUE(allowed.first.ok());
    EXPECT_EQ(allowed.second.error_code(), 0);
}

TEST_F(ItemServiceTest, GetMailboxFiltersExpiredAndPaginates)
{
    const uint64_t now = GetCurrentTimestamp();
    repository_->CreateMail(BuildMail("mail-live", kSteamId, 1001, 1, ITEM_CONTAINER_CONSUMABLE));
    repository_->CreateMail(BuildMail("mail-expired", kSteamId, 1002, 1, ITEM_CONTAINER_CONSUMABLE, now - 10));

    ::ItemService::GetMailboxRequest request;
    request.set_steam_id(kSteamId);
    request.set_limit(10);
    ::ItemService::GetMailboxResponse response;
    grpc::ClientContext context;
    const auto status = stub_->GetMailbox(&context, request, &response);
    ASSERT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), 0);
    EXPECT_EQ(response.total(), 1u);
    ASSERT_EQ(response.mails_size(), 1);
    EXPECT_EQ(response.mails(0).mail_id(), std::string("mail-live"));
    EXPECT_EQ(response.mails(0).attachment_count(), 1u);

    ::ItemService::GetMailboxRequest include_all;
    include_all.set_steam_id(kSteamId);
    include_all.set_include_expired(true);
    ::ItemService::GetMailboxResponse all_response;
    grpc::ClientContext all_context;
    stub_->GetMailbox(&all_context, include_all, &all_response);
    EXPECT_EQ(all_response.total(), 2u);
}

TEST_F(ItemServiceTest, ClaimMailGrantsMaterialsIntoMaterialContainer)
{
    repository_->CreateMail(BuildMail("mail-claim", kSteamId, 2001, 1200, ITEM_CONTAINER_MATERIAL));

    ::ItemService::ClaimMailRequest request;
    request.set_steam_id(kSteamId);
    request.set_mail_id("mail-claim");
    request.set_idempotency_key("claim-key");
    ::ItemService::ClaimMailResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    const auto status = stub_->ClaimMail(&context, request, &response);
    ASSERT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), 0);
    EXPECT_EQ(response.total_item_count(), 1200u);
    // 1200 = 999 + 201，拆成两个材料堆
    EXPECT_EQ(response.granted_instance_ids_size(), 2);

    const auto inventory = FetchInventory(stub_.get());
    EXPECT_EQ(inventory.total(), 2);
    EXPECT_EQ(inventory.items(0).count() + inventory.items(1).count(), 1200u);
}

TEST_F(ItemServiceTest, ClaimMailTwiceReturnsAlreadyClaimed)
{
    repository_->CreateMail(BuildMail("mail-dup", kSteamId, 1001, 1, ITEM_CONTAINER_CONSUMABLE));

    auto claim = [&]() {
        ::ItemService::ClaimMailRequest request;
        request.set_steam_id(kSteamId);
        request.set_mail_id("mail-dup");
        request.set_idempotency_key("claim-dup-key");
        ::ItemService::ClaimMailResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        stub_->ClaimMail(&context, request, &response);
        return response;
    };

    EXPECT_EQ(claim().error_code(), 0);
    EXPECT_EQ(claim().error_code(), ErrorCode::MAIL_ALREADY_CLAIMED);
}

TEST_F(ItemServiceTest, ClaimMailExpiredReturnsMailExpired)
{
    repository_->CreateMail(
        BuildMail("mail-old", kSteamId, 1001, 1, ITEM_CONTAINER_CONSUMABLE, GetCurrentTimestamp() - 10));

    ::ItemService::ClaimMailRequest request;
    request.set_steam_id(kSteamId);
    request.set_mail_id("mail-old");
    ::ItemService::ClaimMailResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    stub_->ClaimMail(&context, request, &response);
    EXPECT_EQ(response.error_code(), ErrorCode::MAIL_EXPIRED);
}

TEST_F(ItemServiceTest, RevokeMailOnlyBeforeClaim)
{
    repository_->CreateMail(BuildMail("mail-revoke", kSteamId, 1001, 1, ITEM_CONTAINER_CONSUMABLE));
    repository_->CreateMail(BuildMail("mail-revoked-after", kSteamId, 1002, 1, ITEM_CONTAINER_CONSUMABLE));

    auto revoke = [&](const std::string& mail_id, const std::string& key) {
        ::ItemService::RevokeMailRequest request;
        request.set_steam_id(kSteamId);
        request.set_mail_id(mail_id);
        request.set_reason("probe");
        request.set_idempotency_key(key);
        ::ItemService::RevokeMailResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        auto status = stub_->RevokeMail(&context, request, &response);
        return std::make_pair(status, response);
    };

    const auto first = revoke("mail-revoke", "revoke-key-1");
    EXPECT_TRUE(first.first.ok());
    EXPECT_EQ(first.second.error_code(), 0);
    EXPECT_TRUE(first.second.revoked());

    const auto again = revoke("mail-revoke", "revoke-key-2");
    EXPECT_EQ(again.second.error_code(), ErrorCode::MAIL_REVOKED);

    ::ItemService::ClaimMailRequest claim;
    claim.set_steam_id(kSteamId);
    claim.set_mail_id("mail-revoked-after");
    ::ItemService::ClaimMailResponse claim_response;
    grpc::ClientContext claim_context;
    AsInternal(claim_context);
    stub_->ClaimMail(&claim_context, claim, &claim_response);
    ASSERT_EQ(claim_response.error_code(), 0);

    const auto claimed_revoke = revoke("mail-revoked-after", "revoke-key-3");
    EXPECT_EQ(claimed_revoke.second.error_code(), ErrorCode::MAIL_ALREADY_CLAIMED);
}

TEST_F(ItemServiceTest, GetTowerGateStatusReturnsSeededShards)
{
    repository_->AddGateFragments(kSteamId, kTowerId, 1, 2);
    repository_->AddGateFragments(kSteamId, kTowerId, 2, 3);

    ::ItemService::GetTowerGateStatusRequest request;
    request.set_steam_id(kSteamId);
    request.set_tower_id(kTowerId);
    ::ItemService::GetTowerGateStatusResponse response;
    grpc::ClientContext context;
    const auto status = stub_->GetTowerGateStatus(&context, request, &response);
    ASSERT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), 0);
    ASSERT_EQ(response.gates_size(), 2);
    EXPECT_EQ(response.gates(0).current_fragments(), 2u);
    EXPECT_FALSE(response.gates(0).unlocked());
    EXPECT_EQ(response.gates(1).current_fragments(), 3u);
}

TEST_F(ItemServiceTest, UnlockTowerGateRequiresThreeShards)
{
    repository_->AddGateFragments(kSteamId, kTowerId, kTowerGateId, 2);

    auto unlock = [&](uint32_t reported, const std::string& key) {
        ::ItemService::UnlockTowerGateRequest request;
        request.set_steam_id(kSteamId);
        request.set_tower_id(kTowerId);
        request.set_gate_id(kTowerGateId);
        request.set_collected_fragments(reported);
        request.set_idempotency_key(key);
        ::ItemService::UnlockTowerGateResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        auto status = stub_->UnlockTowerGate(&context, request, &response);
        return std::make_pair(status, response);
    };

    const auto insufficient = unlock(2, "gate-key-1");
    EXPECT_EQ(insufficient.second.error_code(), ErrorCode::GATE_SHARD_INSUFFICIENT);

    const auto mismatched = unlock(5, "gate-key-2");
    EXPECT_EQ(mismatched.second.error_code(), ErrorCode::GATE_SHARD_MISMATCH);

    repository_->AddGateFragments(kSteamId, kTowerId, kTowerGateId, 1);
    const auto success = unlock(3, "gate-key-3");
    EXPECT_TRUE(success.first.ok());
    EXPECT_EQ(success.second.error_code(), 0);
    EXPECT_TRUE(success.second.gate().unlocked());
    EXPECT_EQ(success.second.gate().current_fragments(), 0u);

    const auto again = unlock(3, "gate-key-4");
    EXPECT_EQ(again.second.error_code(), ErrorCode::GATE_ALREADY_UNLOCKED);
}

TEST_F(ItemServiceTest, UnlockTowerGateRejectsGateNotOwnedByTower)
{
    // 配置里 T_FROST_01 只对应 gate 1；上报 gate 2 说明目标门不归属该塔
    repository_->AddGateFragments(kSteamId, kTowerId, 2, 3);

    ::ItemService::UnlockTowerGateRequest request;
    request.set_steam_id(kSteamId);
    request.set_tower_id(kTowerId);
    request.set_gate_id(2);
    request.set_collected_fragments(3);
    request.set_idempotency_key("gate-wrong-owner");
    ::ItemService::UnlockTowerGateResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    ASSERT_TRUE(stub_->UnlockTowerGate(&context, request, &response).ok());

    EXPECT_EQ(response.error_code(), ErrorCode::GATE_NOT_OWNED_BY_TOWER);
    EXPECT_FALSE(response.gate().unlocked());

    ::ItemService::GetTowerGateStatusRequest status_request;
    status_request.set_steam_id(kSteamId);
    status_request.set_tower_id(kTowerId);
    ::ItemService::GetTowerGateStatusResponse status_response;
    grpc::ClientContext status_context;
    stub_->GetTowerGateStatus(&status_context, status_request, &status_response);
    ASSERT_EQ(status_response.gates_size(), 1);
    EXPECT_EQ(status_response.gates(0).gate_id(), 2u);
    EXPECT_FALSE(status_response.gates(0).unlocked());
    EXPECT_EQ(status_response.gates(0).current_fragments(), 3u);
}

TEST_F(ItemServiceTest, UnlockTowerGateRejectsTowerMissingFromGateMap)
{
    repository_->AddGateFragments(kSteamId, "T_UNKNOWN_01", 1, 3);

    ::ItemService::UnlockTowerGateRequest request;
    request.set_steam_id(kSteamId);
    request.set_tower_id("T_UNKNOWN_01");
    request.set_gate_id(1);
    request.set_collected_fragments(3);
    request.set_idempotency_key("gate-unknown-tower");
    ::ItemService::UnlockTowerGateResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    ASSERT_TRUE(stub_->UnlockTowerGate(&context, request, &response).ok());

    EXPECT_EQ(response.error_code(), ErrorCode::GATE_NOT_OWNED_BY_TOWER);
}

TEST_F(ItemServiceTest, UnlockTowerGateReplaysIdempotentRequest)
{
    repository_->AddGateFragments(kSteamId, kTowerId, kTowerGateId, 3);

    auto unlock = [&]() {
        ::ItemService::UnlockTowerGateRequest request;
        request.set_steam_id(kSteamId);
        request.set_tower_id(kTowerId);
        request.set_gate_id(kTowerGateId);
        request.set_collected_fragments(3);
        request.set_idempotency_key("gate-idem-key");
        ::ItemService::UnlockTowerGateResponse response;
        grpc::ClientContext context;
        AsInternal(context);
        stub_->UnlockTowerGate(&context, request, &response);
        return response;
    };

    const auto first = unlock();
    const auto replay = unlock();
    EXPECT_EQ(first.error_code(), 0);
    EXPECT_TRUE(replay.replayed());
    EXPECT_EQ(replay.error_code(), 0);
    EXPECT_TRUE(replay.gate().unlocked());
}

TEST_F(ItemServiceTest, GetMailboxRejectsInvalidSteamId)
{
    ::ItemService::GetMailboxRequest request;
    ::ItemService::GetMailboxResponse response;
    grpc::ClientContext context;
    const auto status = stub_->GetMailbox(&context, request, &response);
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::INVALID_PARAMETER);
}

TEST_F(ItemServiceTest, GetTowerGateStatusRejectsMissingTower)
{
    ::ItemService::GetTowerGateStatusRequest request;
    request.set_steam_id(kSteamId);
    ::ItemService::GetTowerGateStatusResponse response;
    grpc::ClientContext context;
    const auto status = stub_->GetTowerGateStatus(&context, request, &response);
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::INVALID_PARAMETER);
}

// ---------------- UseItem（P1 已实现） ----------------

namespace
{
std::string GrantItem(::ItemService::ItemService::Stub* stub, uint32_t item_id, uint32_t count,
                      const std::string& key)
{
    ::ItemService::AdminGrantItemRequest request;
    request.set_steam_id(kSteamId);
    request.set_item_id(item_id);
    request.set_count(count);
    request.set_reason("test");
    request.set_idempotency_key(key);
    ::ItemService::AdminGrantItemResponse response;
    grpc::ClientContext context;
    context.AddMetadata(ItemCallGuard::kCallerMetadata, "AdminTool");
    context.AddMetadata(ItemCallGuard::kTokenMetadata, kInternalToken);
    const auto status = stub->AdminGrantItem(&context, request, &response);
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    return response.instance_id();
}
}

TEST_F(ItemServiceTest, UseItemConsumesConsumable)
{
    const std::string instance_id = GrantItem(stub_.get(), 1001, 3, "use-grant-1");
    ASSERT_FALSE(instance_id.empty());

    ::ItemService::UseItemRequest request;
    request.set_steam_id(kSteamId);
    request.set_instance_id(instance_id);
    request.set_count(2);
    request.set_idempotency_key("use-key-1");
    ::ItemService::UseItemResponse response;
    grpc::ClientContext context;
    AsInternal(context, "TowerClimbService");
    const auto status = stub_->UseItem(&context, request, &response);
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);

    ::ItemService::GetItemInstanceRequest query;
    query.set_steam_id(kSteamId);
    query.set_instance_id(instance_id);
    ::ItemService::GetItemInstanceResponse instance;
    grpc::ClientContext query_context;
    stub_->GetItemInstance(&query_context, query, &instance);
    EXPECT_EQ(instance.item().count(), 1u);
}

TEST_F(ItemServiceTest, UseItemRejectsNonConsumable)
{
    const std::string instance_id = GrantItem(stub_.get(), 1002, 1, "use-grant-2");
    ASSERT_FALSE(instance_id.empty());

    ::ItemService::UseItemRequest request;
    request.set_steam_id(kSteamId);
    request.set_instance_id(instance_id);
    request.set_count(1);
    request.set_idempotency_key("use-key-2");
    ::ItemService::UseItemResponse response;
    grpc::ClientContext context;
    AsInternal(context, "TowerClimbService");
    const auto status = stub_->UseItem(&context, request, &response);
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(response.error_code(), ErrorCode::ITEM_NOT_USABLE);
}

TEST_F(ItemServiceTest, UseItemIsIdempotent)
{
    const std::string instance_id = GrantItem(stub_.get(), 1001, 2, "use-grant-3");
    ASSERT_FALSE(instance_id.empty());

    ::ItemService::UseItemRequest request;
    request.set_steam_id(kSteamId);
    request.set_instance_id(instance_id);
    request.set_count(1);
    request.set_idempotency_key("use-key-3");

    for (int i = 0; i < 2; ++i)
    {
        ::ItemService::UseItemResponse response;
        grpc::ClientContext context;
        AsInternal(context, "TowerClimbService");
        stub_->UseItem(&context, request, &response);
        EXPECT_EQ(response.error_code(), ErrorCode::SUCCESS);
    }

    ::ItemService::GetItemInstanceRequest query;
    query.set_steam_id(kSteamId);
    query.set_instance_id(instance_id);
    ::ItemService::GetItemInstanceResponse instance;
    grpc::ClientContext query_context;
    stub_->GetItemInstance(&query_context, query, &instance);
    EXPECT_EQ(instance.item().count(), 1u);
}

TEST_F(ItemServiceTest, UseItemRejectsClientCaller)
{
    const std::string instance_id = GrantItem(stub_.get(), 1001, 1, "use-grant-4");
    ASSERT_FALSE(instance_id.empty());

    ::ItemService::UseItemRequest request;
    request.set_steam_id(kSteamId);
    request.set_instance_id(instance_id);
    request.set_count(1);
    request.set_idempotency_key("use-key-4");
    ::ItemService::UseItemResponse response;
    grpc::ClientContext context;  // 无内部调用方 metadata
    const auto status = stub_->UseItem(&context, request, &response);
    EXPECT_EQ(status.error_code(), grpc::StatusCode::PERMISSION_DENIED);
}

// ---------------- 塔门映射配置（Config/tower_gate_map.json） ----------------

TEST(TowerGateCatalogTest, LoadsTowerGateMapFromFile)
{
    const std::string path = "/tmp/endless_tower_gate_map_test.json";
    {
        std::ofstream stream(path);
        ASSERT_TRUE(stream.is_open());
        stream << R"({
  "content_version": 1,
  "towers": [
    {"tower_id": "T_FROST_01", "gate_id": 1},
    {"tower_id": "T_RUST_03", "gate_id": 3}
  ]
})";
    }

    const TowerGateCatalog catalog = TowerGateCatalog::LoadFromFile(path);
    EXPECT_EQ(catalog.Size(), 2u);

    uint32_t gate_id = 0;
    ASSERT_TRUE(catalog.FindGateId("T_RUST_03", &gate_id));
    EXPECT_EQ(gate_id, 3u);
    EXPECT_TRUE(catalog.Owns("T_RUST_03", 3));
    EXPECT_FALSE(catalog.Owns("T_RUST_03", 1));

    EXPECT_FALSE(catalog.FindGateId("T_FROST_02", &gate_id));
    EXPECT_FALSE(catalog.Owns("T_FROST_02", 1));
    std::remove(path.c_str());
}

TEST(TowerGateCatalogTest, SkipsInvalidAndDuplicateEntries)
{
    const std::string path = "/tmp/endless_tower_gate_map_invalid_test.json";
    {
        std::ofstream stream(path);
        ASSERT_TRUE(stream.is_open());
        stream << R"({
  "towers": [
    {"tower_id": "T_FROST_01", "gate_id": 1},
    {"tower_id": "T_FROST_01", "gate_id": 2},
    {"tower_id": "", "gate_id": 1},
    {"tower_id": "T_FROST_02", "gate_id": 0},
    {"gate_id": 3}
  ]
})";
    }

    const TowerGateCatalog catalog = TowerGateCatalog::LoadFromFile(path);
    ASSERT_EQ(catalog.Size(), 1u);
    uint32_t gate_id = 0;
    ASSERT_TRUE(catalog.FindGateId("T_FROST_01", &gate_id));
    EXPECT_EQ(gate_id, 1u);
    std::remove(path.c_str());
}

TEST(TowerGateCatalogTest, MissingFileYieldsEmptyCatalog)
{
    const TowerGateCatalog catalog =
        TowerGateCatalog::LoadFromFile("/nonexistent/tower_gate_map.json");
    EXPECT_TRUE(catalog.Empty());
    EXPECT_FALSE(catalog.Owns("T_FROST_01", 1));
}
