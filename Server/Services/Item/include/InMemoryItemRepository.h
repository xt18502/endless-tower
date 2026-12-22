#pragma once

#include "IItemRepository.h"

#include <mutex>
#include <unordered_map>

// 内存实现：无 MySQL 时降级运行，也是契约/幂等/并发/故障注入测试的默认实现。
class InMemoryItemRepository final : public IItemRepository
{
public:
    explicit InMemoryItemRepository(uint32_t capacity = ITEM_INVENTORY_CAPACITY);

    const char* Name() const override { return "InMemory"; }

    std::vector<ItemInstanceRecord> GetInventory(uint64_t steam_id) override;
    std::optional<ItemInstanceRecord> GetInstance(uint64_t steam_id,
                                                 const std::string& instance_id) override;
    std::vector<ItemInstanceRecord> GetLoadout(uint64_t steam_id) override;
    std::optional<RunSnapshotRecord> GetRunSnapshot(const std::string& run_id) override;
    LedgerPage GetLedger(uint64_t steam_id, uint32_t offset, uint32_t limit) override;

    CommitRunResult CommitRun(const CommitRunRequest& request) override;
    RollbackRunResult RollbackRun(const RollbackRunRequest& request) override;
    GrantResult GrantByMail(const GrantRequest& request) override;
    GrantResult AdminGrant(const GrantRequest& request) override;
    AdminRemoveResult AdminRemove(const AdminRemoveRequest& request) override;
    EquipResult Equip(const EquipRequest& request) override;
    EquipResult Unequip(const EquipRequest& request) override;

    ConsumeResult Consume(const ConsumeRequest& request) override;
    MailboxPage GetMailbox(uint64_t steam_id, uint32_t offset, uint32_t limit,
                           bool include_expired) override;
    ClaimResult ClaimMail(uint64_t steam_id, const std::string& mail_id,
                          const std::string& idempotency_key) override;
    RevokeResult RevokeMail(const RevokeRequest& request) override;
    std::vector<GateRecord> GetTowerGates(uint64_t steam_id, const std::string& tower_id) override;
    UnlockGateResult UnlockTowerGate(const UnlockGateRequest& request) override;
    void CreateMail(const MailRecord& mail) override;
    GateRecord AddGateFragments(uint64_t steam_id, const std::string& tower_id,
                                uint32_t gate_id, uint32_t fragments) override;

    void InjectFault(FaultPoint point) override;

private:
    struct StoredOutcome
    {
        enum class Kind
        {
            None,
            Commit,
            Rollback,
            Grant,
            AdminRemove,
        };

        Kind kind = Kind::None;
        CommitRunResult commit;
        RollbackRunResult rollback;
        GrantResult grant;
        AdminRemoveResult remove;
    };

    ItemInstanceRecord BuildInstance(uint64_t steam_id, const std::string& drop_uid,
                                     uint32_t item_id, uint32_t count, bool bound,
                                     const std::string& source, const std::string& run_id,
                                     uint64_t now);

    void AppendLedgerLocked(const ItemInstanceRecord& instance, int32_t delta,
                            const std::string& reason, const std::string& idempotency_key);

    CommitRunResult CommitRunLocked(const CommitRunRequest& request);

    GrantResult GrantLocked(const GrantRequest& request, const std::string& drop_prefix,
                            const std::string& reason);

    // 建邮件（含 100 封上限顺延），调用方需已持锁
    MailRecord StoreMailLocked(const MailRecord& mail);

    std::mutex mutex_;
    std::unordered_map<uint64_t, std::unordered_map<std::string, ItemInstanceRecord>> inventory_;
    std::unordered_map<std::string, std::string> drop_index_;
    std::unordered_map<std::string, RunSnapshotRecord> snapshots_;
    std::unordered_map<uint64_t, std::vector<ItemLedgerRecord>> ledgers_;
    std::unordered_map<std::string, StoredOutcome> idempotency_;
    uint64_t next_ledger_id_ = 1;
    uint32_t capacity_;
    FaultPoint fault_ = FaultPoint::None;

    // V2 P0：背包版本、邮件、塔门、各写接口的幂等缓存
    std::unordered_map<uint64_t, uint32_t> inventory_versions_;
    std::unordered_map<std::string, MailRecord> mails_;
    std::unordered_map<std::string, GateRecord> gates_;
    std::unordered_map<std::string, ConsumeResult> consume_idempotency_;
    std::unordered_map<std::string, RevokeResult> revoke_idempotency_;
    std::unordered_map<std::string, UnlockGateResult> unlock_idempotency_;

    static std::string GateKey(uint64_t steam_id, const std::string& tower_id, uint32_t gate_id)
    {
        return std::to_string(steam_id) + "|" + tower_id + "|" + std::to_string(gate_id);
    }
};
