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
    // V2：容器（0=未指定 1=消耗品 2=仓库 3=材料）、赛季绑定与过期时间
    uint32_t container = 0;
    std::string season_id;
    uint64_t expires_at = 0;
};

// 容器与容量（材料容器按实例堆叠数计格；单实例最多 999，count 为真实片数）
inline constexpr uint32_t ITEM_CONTAINER_UNSPECIFIED = 0;
inline constexpr uint32_t ITEM_CONTAINER_CONSUMABLE = 1;
inline constexpr uint32_t ITEM_CONTAINER_WAREHOUSE = 2;
inline constexpr uint32_t ITEM_CONTAINER_MATERIAL = 3;

inline constexpr uint32_t ITEM_CONSUMABLE_CAPACITY = 20;
inline constexpr uint32_t ITEM_WAREHOUSE_CAPACITY = 100;
inline constexpr uint32_t ITEM_MATERIAL_CAPACITY = 200;
inline constexpr uint32_t ITEM_MATERIAL_STACK_LIMIT = 999;
inline constexpr uint64_t ITEM_MAIL_EXPIRE_SECONDS = 30ULL * 24 * 60 * 60;
inline constexpr uint32_t ITEM_MAILBOX_CAPACITY = 100;
inline constexpr uint32_t TOWER_GATE_REQUIRED_FRAGMENTS = 3;

struct RunDropInput
{
    std::string drop_uid;
    uint32_t item_id = 0;
    uint32_t count = 0;
    bool bound = false;
    // 邮件附件专用：0=未指定（仓库），3=材料容器
    uint32_t container = 0;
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
    // GrantByMail 走邮件：返回邮件 ID 与附件数，实例在 ClaimMail 时才落库
    std::string mail_id;
    uint32_t attachment_count = 0;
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
    ConsumeAfterFirstDeduct,
    ClaimAfterFirstGrant,
};

// ==================== V2 P0：消耗 / 邮件 / 塔门 ====================

// 与 proto ConsumeReason 对齐
inline constexpr int32_t CONSUME_REASON_BREAKTHROUGH = 1;
inline constexpr int32_t CONSUME_REASON_VARIANT_UNLOCK = 2;
inline constexpr int32_t CONSUME_REASON_OTHER = 3;
// 内部专用：UseItem 走消耗链路但不经 ConsumeItems RPC，仅用于流水口径
inline constexpr int32_t CONSUME_REASON_USE_ITEM = 4;

struct ConsumeItemInput
{
    std::string instance_id;
    uint32_t item_id = 0;
    uint32_t count = 0;
};

struct ConsumeRequest
{
    uint64_t steam_id = 0;
    std::vector<ConsumeItemInput> items;
    int32_t reason = 0;
    std::string idempotency_key;
    uint32_t expected_inventory_version = 0;  // 0 表示不校验
};

struct ConsumeResult
{
    int32_t error_code = 0;
    std::string result_sig;
    uint32_t inventory_version = 0;
    bool replayed = false;
};

struct MailAttachmentRecord
{
    std::string attachment_id;
    uint32_t item_id = 0;
    uint32_t count = 0;
    bool bound = false;
    uint32_t container = ITEM_CONTAINER_CONSUMABLE;
    std::string season_id;
    uint64_t expires_at = 0;
    std::string granted_instance_id;
};

struct MailRecord
{
    std::string mail_id;
    uint64_t steam_id = 0;
    std::string sender;
    std::string title;
    uint32_t mail_type = 0;
    uint64_t created_at = 0;
    uint64_t expires_at = 0;
    bool claimed = false;
    bool revoked = false;
    std::vector<MailAttachmentRecord> attachments;
};

struct MailboxPage
{
    std::vector<MailRecord> mails;
    uint32_t total = 0;
};

struct ClaimResult
{
    int32_t error_code = 0;
    std::vector<std::string> granted_instance_ids;
    uint32_t total_item_count = 0;
};

struct RevokeRequest
{
    uint64_t steam_id = 0;
    std::string mail_id;
    std::string reason;
    std::string idempotency_key;
};

struct RevokeResult
{
    int32_t error_code = 0;
    bool revoked = false;
    bool replayed = false;
};

struct GateRecord
{
    std::string tower_id;
    uint32_t gate_id = 0;
    uint32_t required_fragments = TOWER_GATE_REQUIRED_FRAGMENTS;
    uint32_t current_fragments = 0;
    bool unlocked = false;
    uint64_t unlocked_at = 0;
};

struct UnlockGateRequest
{
    uint64_t steam_id = 0;
    std::string tower_id;
    uint32_t gate_id = 0;
    uint32_t collected_fragments = 0;
    std::string idempotency_key;
};

struct UnlockGateResult
{
    int32_t error_code = 0;
    GateRecord gate;
    bool replayed = false;
};

inline constexpr uint32_t ITEM_EQUIP_SLOT_COUNT = 6;
inline constexpr uint32_t ITEM_INVENTORY_CAPACITY = 200;
