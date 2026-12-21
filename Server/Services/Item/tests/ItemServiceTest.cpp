#include <gtest/gtest.h>

#include "InMemoryItemRepository.h"
#include "ItemCallGuard.h"
#include "ItemServiceImpl.h"
#include "ItemSigner.h"
#include "../../../Common/include/ErrorCode.h"

#include <grpcpp/grpcpp.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr uint64_t kSteamId = 76561198000000001ULL;
constexpr const char* kInternalToken = "test-internal-token";

class ItemServiceTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        repository_ = std::make_shared<InMemoryItemRepository>();
        service_ = std::make_unique<ItemServiceImpl>(repository_, kInternalToken);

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
    ASSERT_EQ(InventorySize(), 1u);

    ::ItemService::GrantByMailRequest duplicate = request;
    duplicate.set_idempotency_key("mail-key-2");
    ::ItemService::GrantByMailResponse duplicate_response;
    grpc::ClientContext duplicate_context;
    AsInternal(duplicate_context, "SeasonService");
    stub_->GrantByMail(&duplicate_context, duplicate, &duplicate_response);
    EXPECT_EQ(duplicate_response.error_code(), ErrorCode::DUPLICATE_DROP);
    EXPECT_EQ(InventorySize(), 1u);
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

// P1 后置：UseItem 明确返回 UNIMPLEMENTED
TEST_F(ItemServiceTest, UseItemIsDeferred)
{
    ::ItemService::UseItemRequest request;
    request.set_steam_id(kSteamId);
    request.set_instance_id("any");
    request.set_count(1);
    ::ItemService::UseItemResponse response;
    grpc::ClientContext context;
    AsInternal(context);
    auto status = stub_->UseItem(&context, request, &response);
    EXPECT_EQ(status.error_code(), grpc::StatusCode::UNIMPLEMENTED);
}
