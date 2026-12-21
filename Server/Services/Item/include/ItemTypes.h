#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// ItemService 领域模型：与 proto 解耦，便于 repository 抽象与单元测试

struct ItemInstanceRecord
{
    std::string instance_id;
    uint64_t steam_id = 0;
    uint32_t item_id = 0;
    uint32_t count = 0;
    bool bound = false;
    int32_t slot_index = -1;  // -1 表示未装备
    uint32_t version = 0;
    uint64_t acquired_at = 0;
    std::string source;   // run_drop / mail / admin_grant
    std::string run_id;
    std::string drop_uid;
};

struct RunDropInput
{
    std::string drop_uid;
    uint32_t item_id = 0;
    uint32_t count = 0;
    bool bound = false;
};

struct RunSnapshotRecord
{
    std::string run_id;
    uint64_t steam_id = 0;
    std::string snapshot_sha;
    std::string result_sig;
    std::vector<RunDropInput> drops;
    bool committed = false;
    bool rolled_back = false;
    uint64_t created_at = 0;
    uint64_t committed_at = 0;
};

struct ItemLedgerRecord
{
    uint64_t ledger_id = 0;
    uint64_t steam_id = 0;
    std::string instance_id;
    uint32_t item_id = 0;
    int32_t delta = 0;
    std::string reason;
    std::string run_id;
    std::string drop_uid;
    std::string idempotency_key;
    uint32_t version = 0;
    uint64_t created_at = 0;
};

struct LedgerPage
{
    std::vector<ItemLedgerRecord> entries;
    uint64_t total = 0;
};

struct CommitRunRequest
{
    uint64_t steam_id = 0;
    std::string run_id;
    std::string snapshot_sha;
    std::string idempotency_key;
    std::vector<RunDropInput> drops;
    uint32_t floor_number = 0;
};

struct CommitRunResult
{
    int32_t error_code = 0;
    std::string run_id;
    std::string snapshot_sha;
    std::string result_sig;
    std::vector<std::string> granted_instance_ids;
    uint32_t total_item_count = 0;
    bool replayed = false;
};

struct RollbackRunRequest
{
    uint64_t steam_id = 0;
    std::string run_id;
    std::string reason;
    std::string idempotency_key;
};

struct RollbackRunResult
{
    int32_t error_code = 0;
    std::string run_id;
    uint32_t removed_instance_count = 0;
    uint32_t removed_item_count = 0;
    bool replayed = false;
};

// 补发（邮件/运维）共用的请求结构
struct GrantRequest
{
    uint64_t steam_id = 0;
    std::string idempotency_key;
    std::string source;        // mail / admin_grant
    std::string reference_id;  // mail_id / admin 单据号
    std::vector<RunDropInput> items;  // drop_uid 由 repository 依据 source+reference_id 生成
};

struct GrantResult
{
    int32_t error_code = 0;
    std::vector<std::string> granted_instance_ids;
    uint32_t total_item_count = 0;
    bool replayed = false;
};

struct AdminRemoveRequest
{
    uint64_t steam_id = 0;
    std::string instance_id;
    uint32_t expected_version = 0;
    std::string reason;
    std::string idempotency_key;
};

struct AdminRemoveResult
{
    int32_t error_code = 0;
    bool removed = false;
    bool replayed = false;
};

struct EquipRequest
{
    uint64_t steam_id = 0;
    std::string instance_id;
    uint32_t slot_index = 0;
    uint32_t expected_version = 0;
};

struct EquipResult
{
    int32_t error_code = 0;
    ItemInstanceRecord instance;
};

// 故障注入点，测试用于验证事务/回滚路径
enum class FaultPoint
{
    None,
    CommitAfterFirstInsert,
    GrantAfterFirstInsert,
    RollbackBeforeApply,
    EquipBeforeApply,
};

inline constexpr uint32_t ITEM_EQUIP_SLOT_COUNT = 6;
inline constexpr uint32_t ITEM_INVENTORY_CAPACITY = 200;
