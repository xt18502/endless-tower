#pragma once

#include "ItemTypes.h"

// 持久化抽象：业务层只依赖该接口，内存实现用于测试/无 MySQL 的降级运行，
// MySQL 实现见 MySqlItemRepository（表结构见 DataLayer/MySQL/migrations/）。
class IItemRepository
{
public:
    virtual ~IItemRepository() = default;

    virtual const char* Name() const = 0;

    // ---------- 读 ----------
    virtual std::vector<ItemInstanceRecord> GetInventory(uint64_t steam_id) = 0;
    virtual std::optional<ItemInstanceRecord> GetInstance(uint64_t steam_id,
                                                         const std::string& instance_id) = 0;
    virtual std::vector<ItemInstanceRecord> GetLoadout(uint64_t steam_id) = 0;
    virtual std::optional<RunSnapshotRecord> GetRunSnapshot(const std::string& run_id) = 0;
    virtual LedgerPage GetLedger(uint64_t steam_id, uint32_t offset, uint32_t limit) = 0;

    // ---------- 写（均要求原子性与幂等） ----------
    virtual CommitRunResult CommitRun(const CommitRunRequest& request) = 0;
    virtual RollbackRunResult RollbackRun(const RollbackRunRequest& request) = 0;
    virtual GrantResult GrantByMail(const GrantRequest& request) = 0;
    virtual GrantResult AdminGrant(const GrantRequest& request) = 0;
    virtual AdminRemoveResult AdminRemove(const AdminRemoveRequest& request) = 0;
    virtual EquipResult Equip(const EquipRequest& request) = 0;
    virtual EquipResult Unequip(const EquipRequest& request) = 0;

    // ---------- V2 P0：消耗 / 邮件 / 塔门 ----------
    virtual ConsumeResult Consume(const ConsumeRequest& request) = 0;
    virtual MailboxPage GetMailbox(uint64_t steam_id, uint32_t offset, uint32_t limit,
                                   bool include_expired) = 0;
    virtual ClaimResult ClaimMail(uint64_t steam_id, const std::string& mail_id,
                                  const std::string& idempotency_key) = 0;
    virtual RevokeResult RevokeMail(const RevokeRequest& request) = 0;
    virtual std::vector<GateRecord> GetTowerGates(uint64_t steam_id, const std::string& tower_id) = 0;
    virtual UnlockGateResult UnlockTowerGate(const UnlockGateRequest& request) = 0;

    // 测试/运营种子：创建邮件（走 100 封上限顺延）与补充塔门碎片
    virtual void CreateMail(const MailRecord& mail) = 0;
    virtual GateRecord AddGateFragments(uint64_t steam_id, const std::string& tower_id,
                                        uint32_t gate_id, uint32_t fragments) = 0;

    // 故障注入：仅测试使用，默认空实现
    virtual void InjectFault(FaultPoint point) { (void)point; }
};
