#pragma once

#include "IItemRepository.h"

// MySQL 实现：表结构见 DataLayer/MySQL/migrations/001_item_service_v2.sql。
// 写操作全部包在事务中（START TRANSACTION / COMMIT / ROLLBACK），
// drop_uid、idempotency_key 依赖唯一索引兜底防重。
class MySqlItemRepository final : public IItemRepository
{
public:
    MySqlItemRepository() = default;

    const char* Name() const override { return "MySQL"; }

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

private:
    GrantResult GrantLocked(const GrantRequest& request, const std::string& drop_prefix,
                            const std::string& reason);
    EquipResult UpdateSlot(const EquipRequest& request, int32_t new_slot);
};
