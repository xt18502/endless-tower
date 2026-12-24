# 《无尽之塔》Steam发布版 - ItemService 8004 契约核对清单

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.8 |
| 日期 | 2026-12-24 |
| 状态 | 核对清单（已与实际 proto 完全对齐；不改代码） |
| 基线 | 《V2 服务边界文档》v1.5（D-V2-8004 / D-V2-8006 / D-MM-01 / D-V2-8008-01）、联机增补 v1.10 §3.8/§5.2/§5.8/§6.2、`DataLayer/MySQL/schema.sql` |
| 实际 proto | `origin/trae/agent-73464e69d090190b`（2026-12-22 10:02）：`item.proto`、`tower_climb.proto`、`skill_system.proto`、`character_growth.proto`、`anti_cheat.proto`；迁移 `001`/`002`/`003`；`main` 尚未合入，以该分支为实际契约 |
| 当前骨架 | 8004 `ItemService` 共 **20 个 RPC**：6 读 + 5 写 + 2 运维 + 7 个 V2 新 RPC；其中 13 个已实现，`ConsumeItems`/邮件 3 个/塔门 2 个/`UseItem` 共 7 个返回 `UNIMPLEMENTED`。跨 5 个服务的 V2 新 RPC 合计 **19 个已注册未实现**（见 §9.7） |
| 覆盖范围 | 塔之石、塔之石碎片、消耗品、塔门碎片、邮件与道具流水；**不含外观**（外观归 8006 `CosmeticService`，见 V2 文档 D-V2-8006） |

---

## 1. 结论

实际 proto 已补齐到 **20 个 RPC**：`ItemType` 5/6/7、`ItemStack` 9 字段、材料最终语义（单实例堆叠 999）、`ConsumeReason`、`RespondMatchFound`、票据 4 字段、邮件/塔门 5 个 RPC、`LootEntry` 4 个 P-14 字段、003 迁移三张表均已落地，与本清单无契约冲突。

**当前缺口不在契约，而在实现**：跨 5 个服务的 V2 新 RPC 共 **19 个已注册但返回 `UNIMPLEMENTED`**（18 个 P0 + 1 个 P1）。按计划轮次：

| 轮次 | 范围 | RPC 数 |
| --- | --- | --- |
| R1 | 邮件与塔门（M11 前半） | 5 |
| R2 | 材料扣减与成长（M11 后半） | 3 |
| R3 | 塔前匹配（M14） | 4 |
| R4 | 举报与拉黑（M15） | 6 |
| R5 | `UseItem`（P1） | 1 |

服务端下一步：

1. 按 R1–R4 依次实现 18 个 P0，全部替换 `UNIMPLEMENTED` 为结构化 `error_code`；
2. 材料页按最终口径实现：单实例堆叠 **999**、`count` 返真实数量、`ConsumeItems` 按 `instance_id + count` 扣；`item.proto` 的旧注释“逐实例 count=1”作废，需改注释但不改字段；
3. `LootEntry` 按 §9.5 执行 P-14：`tier` 1–6、`whole_stone_rate_bp` 万分比、金/红 `whole_stone_allowed=false`、蓝紫 `pity_pool` 分池；
4. 邮件按 §9.6：`MailSummary.expires_at` 为 30 天、附件 `MailAttachment.expires_at` 独立过期、领取全有或全无。

---

## 2. V2 权威 RPC 清单

> 口径说明：本节保留业务能力与调用方；**实际字段名、字段编号、消息类型以 §9 为准**。两者冲突时以 §9 的实际 proto 为准，不再回改本节的历史字段描述。

### 2.1 必须实现（P0）

| # | RPC | 方向/调用方 | 请求字段 | 响应字段 | 说明 |
| --- | --- | --- | --- | --- | --- |
| 1 | `GetInventory` | 客户端（经网关） | `steam_id`、`filter`、`page`、`inventory_version`（可选） | `error_code`、`items[]`、`total`、`next_cursor`、`inventory_version` | 分页读取；不得一次性返回全背包 |
| 2 | `GetItemInfo` | 客户端/8003 | `item_ids[]`、`content_version` | `error_code`、`items[]`（静态元数据）、`content_version` | 只读静态定义，不返回玩家实例 |
| 3 | `GetItemInstance` | 客户端/8003 | `steam_id`、`instance_id` | `error_code`、`item`（`ItemStack`） | 单实例详情；校验归属 |
| 4 | `GetLoadout` | 客户端/8003 | `steam_id` | `error_code`、`slots[]`、`loadout_version` | 8003 聚合战力时读取 |
| 5 | `EquipItem` | 客户端（经网关） | `steam_id`、`instance_id`、`slot`、`expected_loadout_version`、`idempotency_key` | `error_code`、`loadout`、`loadout_version` | 乐观锁；槽位合法性；绑定/职业限制 |
| 6 | `UnequipItem` | 客户端（经网关） | `steam_id`、`slot` 或 `instance_id`、`expected_loadout_version`、`idempotency_key` | `error_code`、`loadout`、`loadout_version` | 与装备共用版本号 |
| 7 | `GetLootSnapshot` | 8003（元数据）/ DS（内容） | `snapshot_sha` 或 `season_id + tower_id + content_version` | `error_code`、`snapshot_sha`、`version`、`entries[]`、`created_at` | DS 只读；校验 sha256；不返回玩家数据 |
| 8 | `CommitRunDrops` | 8003 | `run_id`、`run_seed`、`snapshot_sha`、`checkpoints[]`、`pickup_events[]`、`result_sig`、`idempotency_key` | `error_code`、`granted_count`、`rejected_count`、`granted_items[]`、`rejection_reasons[]`、`ledger_ref` | **唯一结算入库入口**；幂等 + 事务 + 上限校验 |
| 9 | `RollbackRunDrops` | 8003/运营 | `run_id`、`reason`、`idempotency_key` | `error_code`、`rolled_back_count`、`ledger_ref` | 仅异常/补偿；写反向流水 |
| 10 | `GrantByMail` | 运营/8003 | `steam_id`、`items[]`、`reason`、`operator_id`、`idempotency_key` | `error_code`、`mail_id`、`granted_count`、`expire_at` | 运营补发；附件固定 30 天过期；必须审计 |
| 11 | `GetItemLedger` | 客户端/运营 | `steam_id`、`cursor`、`limit`、`change_types[]` | `error_code`、`entries[]`、`next_cursor` | 道具流水；客服/申诉 |

### 2.2 建议纳入（P1，首期可后置）

| # | RPC | 请求字段 | 响应字段 | 说明 |
| --- | --- | --- | --- | --- |
| 12 | `UseItem` | `steam_id`、`instance_id`、`count`、`context`（`run_id`/`floor_index`/`source`）、`idempotency_key` | `error_code`、`changes[]`、`inventory_version` | 消耗品使用与塔之石/碎片合成；必须服务端校验，不允许客户端直接扣道具 |

### 2.3 邮件、塔门碎片与材料扣减（P0，v1.3 新增）

| # | RPC | 方向/调用方 | 请求字段 | 响应字段 | 说明 |
| --- | --- | --- | --- | --- | --- |
| 13 | `GetMailbox` | 客户端（经网关） | `steam_id`、`offset`、`limit`、`include_expired` | `error_code`、`mails[]`（`MailSummary`）、`total` | 只读列表；`expires_at` 30 天供倒计时 |
| 14 | `ClaimMail` | 客户端（经网关） | `steam_id`、`mail_id`、`idempotency_key` | `error_code`、`granted_instance_ids[]`、`total_item_count`、`replayed` | **全有或全无**；背包满返回 `INVENTORY_FULL`，邮件保持未领取 |
| 15 | `RevokeMail` | 运营 | `steam_id`、`mail_id`、`reason`、`idempotency_key` | `error_code`、`revoked`、`replayed` | 仅未领取可撤回；已领取只能走补偿 |
| 16 | `GetTowerGateStatus` | 客户端/8003 | `steam_id`、`tower_id` | `error_code`、`gates[]`（`TowerGateStatus`：`gate_id`/`required_fragments`/`current_fragments`/`unlocked`/`unlocked_at`） | 塔门开启状态；复合主键 `(steam_id, tower_id, gate_id)` |
| 17 | `UnlockTowerGate` | 客户端（经网关） | `steam_id`、`tower_id`、`gate_id`、`idempotency_key` | `error_code`、`gate`（`TowerGateStatus`）、`replayed` | 按 `tower_id` 查配置门号：`gate_id` 与映射不一致或该塔未收录返回 `GATE_NOT_OWNED_BY_TOWER(-44)`，**不落库、不扣碎片**；通过后校验碎片数量与 `gate_id`；写 `tower_gate_unlock`；幂等 |
| 18 | `ConsumeItems` | 8001/8002（内部） | `steam_id`、`items[]`（`instance_id`/`item_id`/`count`）、`reason`（`ConsumeReason`）、`idempotency_key` | `error_code`、`result_sig`、`replayed` | **按实例批量原子扣减**；供突破/变体解锁；不做客户端调用；不足则全失败 |

> 合计 **17 个 P0**（§2.1 的 11 个，其中 `GrantByMail` 已含在 #10，本节不重复；§2.3 新增 6 个，含 `ConsumeItems`）+ 1 个 P1。`GrantByMail` 的 30 天过期与审计要求见 §3.2。

### 2.4 非权威/应降级

| 当前 RPC | 处置 | 原因 |
| --- | --- | --- |
| `AddItem` | **删除或改名 `AdminGrantItem`**，仅运维内网 + operator 鉴权 | 直接加道具绕过快照/幂等/审计，不能作为 V2 公开写接口 |
| `RemoveItem` | **删除或改名 `AdminRemoveItem`**；正常消耗走 `UseItem`，回滚走 `RollbackRunDrops` | 直接删除无来源/无流水，易造成资损与无法审计 |

---

## 3. 权威消息与字段清单

### 3.1 通用类型

| 消息 | 字段 | 约束 |
| --- | --- | --- |
| `ItemStack` | **实际 9 字段**：`instance_id=1`、`item_id=2`、`item_type=3`、`count=4`、`bound=5`、`container=6`、`season_id=7`、`expires_at=8`、`acquired_at=9` | **单实例可堆叠 999，`count` 为真实数量**；材料容器不再逐实例 `count=1`；`instance_id` 代表这一堆；`expires_at` 仅赛季材料非空 |
| `ItemMeta` | `item_id`、`name_key`、`item_type`、`max_stack`、`tradable`、`bound_on_pickup`、`content_version` | 静态定义；材料 `max_stack=999`；游戏内道具 `tradable` 恒为 false |
| `ItemFilter` | `item_type`、`bound`、`source`、`state` | 全部可选；空=不过滤 |
| `PageRequest` | `offset`、`limit`、`cursor` | `limit` 上限建议 100；游标优先 |
| `EquippedSlot` | `slot`、`instance_id`、`item_id` | `slot` 为枚举；同一实例不能占多个槽 |
| `Loadout` | `slots[]`、`loadout_version` | 版本号用于乐观锁 |
| `LootEntry` | **实际 9 字段**：`item_id=1`、`weight=2`、`min_count=3`、`max_count=4`、`floor_cap=5`、`tier=6`、`whole_stone_rate_bp=7`、`whole_stone_allowed=8`、`pity_pool=9` | `tier` 1–6（白/绿/蓝/紫/金/红）；`whole_stone_rate_bp` 为万分比；金/红 `whole_stone_allowed` 固定 false；`pity_pool` 蓝紫分池（`BLUE_PITY`/`PURPLE_PITY`） |
| `ConsumeReason` | `0 UNSPECIFIED`、`1 BREAKTHROUGH`、`2 VARIANT_UNLOCK`、`3 OTHER` | 三值用途；`OTHER` 需运营白名单；替换原自由字符串 `reason` |
| `TierRule` | `tier`、`whole_stone_rate_bp`、`whole_stone_allowed`、`pity_pool`、`pity_threshold`、`shard_item_id` | P-14：蓝 300bp、紫 120bp、金/红 0 且禁止整石 |
| `FloorCheckpoint` | `floor_index`、`cleared_at`、`elapsed_ms`、`digest` | 与 8003 检查点一致 |
| `PickupEvent` | `drop_uid`、`floor_index`、`source_uid`、`item_id`、`owner_steam_id`、`loot_scope`、`picked_at` | 只接受已拾取事件；`owner_steam_id` 必填且与 `drop_uid` 内 `steam_id` 一致 |
| `GrantedItem` | `instance_id`、`item_id`、`count`、`drop_uid` | 结算回执 |
| `LedgerEntry` | `ledger_id`、`change_type`、`instance_id`、`item_id`、`delta`、`ref`、`created_at` | 只追加，不修改；新增 `MAIL_EXPIRED`/`GATE_SHARD_CONVERTED` |
| `ItemContext` | `run_id`、`floor_index`、`source` | 使用/消耗上下文 |
| `MailSummary` | `mail_id=1`、`sender=2`、`title=3`、`mail_type=4`、`created_at=5`、`expires_at=6`、`claimed=7`、`revoked=8`、`attachment_count=9` | 邮件 30 天过期；`mail_type` 0 系统/1 运营/2 补发 |
| `MailAttachment` | `attachment_id=1`、`item_id=2`、`count=3`、`bound=4`、`container=5`、`season_id=6`、`expires_at=7` | 附件独立过期；领取全有或全无；`granted_instance_id` 落库 |
| `TowerGateStatus` | `tower_id=1`、`gate_id=2`、`required_fragments=3`、`current_fragments=4`、`unlocked=5`、`unlocked_at=6` | 与 `tower_gate_unlock` 复合主键 `(steam_id, tower_id, gate_id)` 对应 |

> 本节与实际 proto 一致。`ItemStack` 的 9 个字段已写死；`quality`/`loot_scope`/`owner_steam_id`/`gate_id`/`source`/`run_id`/`drop_uid`/`state`/`created_at`/`updated_at` 列入**后续候选，本轮不做**，不得为它们预留字段号。`LootEntry` 的 P-14 四字段已落地，见 §9.5。

### 3.2 关键字段约束

- `steam_id`：所有玩家数据 RPC 必填；服务端从会话/票据校验，不能只信请求体。
- `instance_id`：字符串（UUIDv7 或 16 字节 hex），全局唯一；不能用自增 int。
- `idempotency_key`：所有写 RPC 必填；作用域建议 `rpc_name + steam_id + key`，TTL ≥ 7 天。
- `run_id` / `run_seed`：`CommitRunDrops` 必填；`run_seed` 只用于复算 `drop_uid`，不落日志明文。
- `snapshot_sha`：64 位 hex；不匹配直接拒绝，不能“尽力而为”。
- `expected_loadout_version`：装备/卸下必填；不匹配返回版本冲突，不静默覆盖。
- `result_sig`：DS 结果签名；8004 只校验格式/存在性，签名验证由 8003/8008 完成。
- `error_code`：统一使用 `int32`；禁止用 `UNIMPLEMENTED` 作为业务错误。
- `bound`：**请求体不得携带**；8004 在入库事务内按 `item_type` 强制写 `true`；任何解绑请求返回 `ITEM_BOUND`。
- `loot_scope`：`PERSONAL` 时 `drop_uid` 必须含 `steam_id`，`PickupEvent.owner_steam_id` 必须与之一致；`TEAM` 时全队一份，`owner_steam_id` 由 DS 分配。
- `gate_id`：仅塔门碎片使用；`(steam_id, tower_id, gate_id)` 唯一；重复获得按配置折算为塔之石碎片并写 `GATE_SHARD_CONVERTED`。**门归属按 `tower_id` 映射、配置表驱动**：8004 启动加载塔门配置，解锁时按 `tower_id` 查配置门号，请求 `gate_id` 与映射不一致、或该塔未收录 → 返回 **`GATE_NOT_OWNED_BY_TOWER(-44)`**，**不落库、不扣碎片**；`GATE_SHARD_MISMATCH(-21)` 仍只表示碎片实例与目标塔门不符/跨塔使用。`GetTowerGateStatus`/`UnlockTowerGate` 已带 `tower_id`/`gate_id`，**proto 不动**（详见《V2 服务边界文档》§2.6）。
- `expires_at`：`MailSummary`/`item_mail` 为 `created_at + 30d`；`MailAttachment.expires_at` 独立过期，不随邮件折算；`ClaimMail` 校验服务端时间，过期返回 `MAIL_EXPIRED`。
- **材料堆叠语义（最终口径）**：单实例可堆叠 **999**；`GetInventory` 返回真实 `count`（不是 1）；`ConsumeItems` 按 `instance_id + count` 扣减，扣到 0 删实例。`item.proto` 中“逐实例 count=1”的旧注释作废，服务端需同步改注释（本轮不改 proto）。
- **外观不在本契约**：`COSMETIC` 类物品不得出现于 `GetInventory`/`CommitRunDrops`；外观由 8006 `CosmeticService` 与 Steam Inventory 承载。

### 3.3 建议错误码

在现有 `ErrorCode`（`SUCCESS/FAILED/INVALID_PARAMETER/DATABASE_ERROR/REDIS_ERROR/RPC_ERROR/UNAUTHORIZED/SERVICE_UNAVAILABLE/INVALID_REQUEST/RESOURCE_NOT_FOUND/INSUFFICIENT_PERMISSIONS`）之外，补充：

| 错误码 | 语义 | 触发场景 |
| --- | --- | --- |
| `IDEMPOTENCY_CONFLICT` | 同一幂等键不同请求体 | 重试参数不一致 |
| `SNAPSHOT_MISMATCH` | 快照哈希/版本不匹配 | 掉落表被替换或版本错 |
| `DROP_NOT_ELIGIBLE` | `drop_uid` 不在可能集合，或 `owner_steam_id` 不符 | 伪造/异常掉落/捡他人掉落 |
| `DROP_ALREADY_GRANTED` | 同一 `drop_uid` 已入库 | 重复结算 |
| `INSUFFICIENT_ITEMS` | 数量不足 | 使用/删除超量 |
| `ITEM_BOUND` | 绑定道具不可交易/不可转移/不可解绑 | 装备/交易/解绑校验 |
| `INVENTORY_FULL` | 背包/堆叠上限 | 入库/领取失败 |
| `LOADOUT_VERSION_CONFLICT` | 装备版本冲突 | 并发改装备 |
| `RUN_NOT_SETTLED` | Run 未到可结算状态 | 提前提交 |
| `CALLER_NOT_ALLOWED` | 调用方无权限 | 客户端直连写接口 |
| `GATE_SHARD_MISMATCH(-21)` | 塔门碎片与目标 `tower_id`/`gate_id` 不符 | 跨塔使用（碎片实例层面，非配置映射） |
| `GATE_NOT_OWNED_BY_TOWER(-44)` | 请求 `gate_id` 与 `tower_id` 的配置门号不一致，或该塔未收录 | 8004 解锁时按 `tower_id` 查配置失败；**不落库、不扣碎片** |
| `GATE_ALREADY_UNLOCKED(-22)` | 塔门已开启 | 重复开门 |
| `MAIL_EXPIRED` | 邮件已过期 | 超期领取 |
| `MAIL_ALREADY_CLAIMED` | 邮件已领取 | 重复领取 |

---

## 4. 与当前骨架的差异

| # | 当前骨架 | V2 权威要求 | 差异/风险 | 处置 |
| --- | --- | --- | --- | --- |
| D-01 | 5 个 RPC | 至少 16 个 P0 RPC + 1 个 P1 | 缺 12 个关键 RPC（实例/装备/快照/结算/回滚/补发/流水/邮件/塔门） | 按 §2.1/§2.3 补齐 |
| D-02 | `AddItem` | 不允许公开直加 | 绕过快照、幂等、审计，可被刷道具 | 删除或改 `AdminGrantItem` |
| D-03 | `RemoveItem` | 正常消耗走 `UseItem`，回滚走 `RollbackRunDrops` | 无来源/无流水删除 | 删除或改 `AdminRemoveItem` |
| D-04 | `GetInventory` 无分页/版本字段 | 游标分页 + `inventory_version` | 大背包超时/并发覆盖 | 补 `page`、`next_cursor`、版本 |
| D-05 | `GetItemInfo` 可能混用实例字段 | 只返回静态 `ItemMeta` | 客户端误把元数据当实例 | 明确拆分 `GetItemInfo` 与 `GetItemInstance` |
| D-06 | 无 `GetLoadout`/`EquipItem`/`UnequipItem` | 装备是核心读写路径 | 8003 无法聚合战力 | 补装备三件套 + 乐观锁 |
| D-07 | 无 `GetLootSnapshot` | DS/8003 需要不可变快照 | 掉落无法复现/校验 | 补快照读 + sha256 |
| D-08 | 无 `CommitRunDrops` | 结算入库唯一入口 | 道具无法由 DS 事实入库 | 补事务 + 幂等 + 上限 |
| D-09 | 无 `RollbackRunDrops`/`GrantByMail` | 异常补偿/运营补发 | 资损无法回滚 | 补反向流水与审计 |
| D-10 | 无 `GetItemLedger` | 客服/申诉/审计 | 无法解释道具来源 | 补只追加流水 |
| D-11 | 全部 `UNIMPLEMENTED` | 结构化错误 + 真实实现 | 监控无法区分“未实现/参数错/冲突” | 按 §3.3 映射 |
| D-12 | 无幂等键 | 所有写 RPC 必须幂等 | 重试重复发道具 | 加 `idempotency_key` + 唯一索引 |
| D-13 | 无 `run_id`/`drop_uid`/`snapshot_sha` | 结算链路必需 | 无法复算/防伪 | 补字段并贯穿 8003/DS/8004 |
| D-14 | 无调用方鉴权 | 8004 只接受 8003/网关受控调用 | 客户端可直连伪造 | mTLS/服务 token + `CALLER_NOT_ALLOWED` |
| D-15 | 无 item 表/事务 | `item_instance`/`item_ledger`/`item_drop_snapshot`/`item_mail`/`mail_attachment`/`tower_gate_unlock` | 数据无处落地 | 新增表方案单独评审；本文不改 schema |
| D-16 | 无测试/指标 | 契约、幂等、并发、故障注入 | 上线即资损风险 | 按 §5 验收 |
| D-17 | 无邮件模型 | 邮件列表/领取/补发/撤回 + 30 天过期 | 赛季奖励与补偿无法触达；过期争议 | 补 §2.3 邮件 RPC + `item_mail`/`mail_attachment` |
| D-18 | 无绑定策略 | 塔之石/碎片/消耗品/塔门碎片全部绑定，无解绑 | 道具可被转移/交易，破坏经济 | `bound` 入库强制 true；错误码 `ITEM_BOUND` |
| D-19 | 无塔门碎片类型与唯一约束 | 新增 `TOWER_GATE_SHARD`；`(steam_id, tower_id, gate_id)` 唯一 | 重复获得/跨塔复用导致塔门被绕过 | 条件唯一索引 + `GATE_SHARD_MISMATCH`；解锁按 `tower_id` 查配置门号，不匹配返回 `GATE_NOT_OWNED_BY_TOWER(-44)` |
| D-20 | 掉落为全队口径 | 联机个人掉落按玩家独立快照 | 同队抢掉落/重复发放 | `loot_scope` + `owner_steam_id` + `drop_uid` 含 `steam_id` |
| D-21 | 无外观边界 | 外观（`COSMETIC`）不得进入 8004 | 8004/8006 双写，资损无法归因 | 契约声明外观归 8006；MP-12 门禁 |
| D-22 | 无三类材料 | `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL` 与独立材料页 | 突破/变体/赛季玩法无载体；材料挤占 20/100 格 | 加枚举 + `container` 字段；`GetInventory` 过滤 |
| D-23 | 无过期模型 | `expires_at` + 过期任务 + 提前 7 天邮件 | 赛季材料永不过期，破坏赛季经济 | 加字段 + 每日任务 + 邮件提醒 |
| D-24 | 无批量原子扣减 | `ConsumeItems`（突破/变体解锁） | 8001/8002 直接改 item 表或多次扣减不一致 | 新增内部 RPC；幂等 + 全有或全无 |

---

## 5. 服务端下一步核对清单

### P0：契约冻结与读路径

- [x] `item.proto` 已补齐到 **20 个 RPC**，邮件/塔门 5 个 P0 与 003 三张表已注册；契约侧无待补字段。
- [x] `AddItem`/`RemoveItem` 已由 `AdminGrantItem`/`AdminRemoveItem` 取代，需确认 operator 鉴权与内网限制。
- [x] 匹配已拆 `MatchmakingService`、定名 `RespondMatchFound`、补齐票据 4 字段；`party_size` 已改 1–4 自选。
- [x] P-14 已落 `LootEntry` 四字段；`ConsumeReason` 三值已落；材料最终语义已定稿（单实例 999 / 真实 `count` / 按 `instance_id + count` 扣），proto 注释待改。
- [ ] `GetInventory`：游标分页、`total`、`inventory_version`、过滤条件；按 §9.4 落实双视图语义。
- [ ] `GetItemInfo`：只返回静态 `ItemMeta`；按 `content_version` 加载配置。
- [ ] `GetItemInstance`：校验 `steam_id` 归属；不存在返回 `RESOURCE_NOT_FOUND`。
- [ ] `GetLoadout`：返回槽位、实例、`loadout_version`；空槽明确表示。
- [ ] 统一错误码：删除 `UNIMPLEMENTED` 业务返回；补 §3.3 错误码映射。
- [ ] 调用方鉴权：8004 只接受 8003（mTLS/服务 token）与网关受控读；客户端直连写返回 `CALLER_NOT_ALLOWED`。

### P0：装备与快照

- [ ] `EquipItem`/`UnequipItem`：槽位枚举、绑定/职业限制、`expected_loadout_version` 乐观锁、幂等键。
- [ ] `GetLootSnapshot`：按 `snapshot_sha` 或 `(run_id, steam_id)` 查询；校验 sha256；DS 只读；`PERSONAL` 快照只含该玩家掉落组与保底。
- [ ] 快照不可变：发布后禁止原地修改；变更必须升 `version`/`content_version`。
- [ ] **P-14 档位规则**：`tier_rules[]` 随快照返回；蓝整石 300bp、紫 120bp、金/红 0；金/红 entry 不得引用 `TOWER_STONE`；发布期静态校验 + 结算期拒绝 `WHOLE_STONE_FORBIDDEN`。
- [ ] **保底分池**：`WHOLE_STONE_PITY` 只含蓝/紫，`SHARD_PITY` 承接金/红；计数键 `(run_id, steam_id, pity_pool)`；Run 结束清零。

### P0：绑定、塔门碎片与邮件

- [ ] `bound` 强制：入库事务内按 `item_type` 写 `true`；请求体带 `bound` 一律忽略；无解绑入口。
- [ ] 塔门碎片：`item_type=TOWER_GATE_SHARD` + 条件唯一 `(steam_id, tower_id, gate_id)`；重复获得折算并写 `GATE_SHARD_CONVERTED`。
- [ ] `UnlockTowerGate`：校验碎片归属与 `gate_id`；已开启返回 `GATE_ALREADY_UNLOCKED`；写 `tower_gate_unlock`；幂等。
- [ ] `GetMailbox`/`ClaimMail`：附件 `expire_at = created_at + 30d`；过期返回 `MAIL_EXPIRED`；领取全有或全无。
- [ ] `GrantByMail`/`RevokeMail`：operator 鉴权；未领取可撤回，已领取不可撤回；全部写审计流水。
- [ ] 邮件指标：过期未领取数、领取失败率、`INVENTORY_FULL` 次数告警。

### P0：结算入库

- [ ] `CommitRunDrops` 请求字段完整：`run_id`、`run_seed`、`snapshot_sha`、`checkpoints`、`pickup_events`、`result_sig`、`idempotency_key`。
- [ ] `drop_uid` 复算：`H(run_seed, floor_index, source_uid, roll_index, loot_scope)`，`PERSONAL` 再并入 `steam_id`；与 DS 一致，否则 `DROP_NOT_ELIGIBLE`。
- [ ] 个人掉落：`PickupEvent.owner_steam_id` 必须与 `drop_uid` 内的 `steam_id` 一致；他人掉落拒绝。
- [ ] 可能集合/数量/稀有度上限校验；超限拒绝并记录原因。
- [ ] 单事务写 `item_instance` + `item_ledger` + 幂等记录；任一步失败整体回滚。
- [ ] 重复提交同 `run_id`/`idempotency_key` 返回首次结果，不重复发。
- [ ] 背包满/堆叠上限返回 `INVENTORY_FULL`，不静默丢弃。

### P1：补偿、审计与使用

- [ ] `RollbackRunDrops`：写反向流水，保留原流水；幂等。
- [ ] `GrantByMail`：operator 鉴权、邮件 ID、审计日志；幂等。
- [ ] `GetItemLedger`：游标分页、按 `change_type` 过滤；只追加。
- [ ] `UseItem`：服务端扣减、上下文校验、幂等；与 8003/DS 的战斗上下文对齐（如首期不做，明确关闭）。
- [ ] 指标：入库成功率、拒绝率、幂等命中率、快照不匹配数、P99 延迟。
- [ ] 日志：`run_id`/`drop_uid`/`instance_id`/`idempotency_key` 可追踪；敏感字段脱敏。

### P2：质量与运维

- [ ] 契约测试：每个 RPC 正常/参数错/权限错/不存在/冲突。
- [ ] 幂等测试：同一请求重试 10 次，实例数与流水数不变。
- [ ] 并发测试：同一玩家同时装备/使用/结算，版本冲突可预期。
- [ ] 故障注入：DB 超时、Redis 超时、8003 重试、快照缺失。
- [ ] 数据核对：`item_instance` 与 `item_ledger` 总量一致；`(run_id, drop_uid)` 唯一。
- [ ] 监控告警：`UNIMPLEMENTED` 计数必须为 0（上线后）；拒绝率突增告警。

---

## 6. 验收口径

| # | 验收项 | 通过标准 |
| --- | --- | --- |
| A-01 | RPC 完整性 | 20 个 RPC 均已注册；18 个 P0 全部实现并返回结构化 `error_code`，`UseItem`（P1）可继续返回 `UNIMPLEMENTED`；跨服务 19 个 V2 RPC 按 §9.7 轮次清零 |
| A-02 | 结算幂等 | 同一 `run_id` + `idempotency_key` 重复 10 次，`item_instance`/`item_ledger` 不重复增长 |
| A-03 | 快照校验 | `snapshot_sha` 不匹配时返回 `SNAPSHOT_MISMATCH`，不写任何道具 |
| A-04 | 掉落防伪 | 伪造 `drop_uid` 返回 `DROP_NOT_ELIGIBLE`；重复 `drop_uid` 返回 `DROP_ALREADY_GRANTED` |
| A-05 | 装备并发 | 两个客户端同时装备，只有一个成功，另一个返回 `LOADOUT_VERSION_CONFLICT` |
| A-06 | 权限 | 客户端直连 8004 写接口返回 `CALLER_NOT_ALLOWED`；8003 调用成功 |
| A-07 | 审计 | 每笔道具变化都能在 `item_ledger` 找到对应流水，且可按 `run_id` 追溯 |
| A-08 | 兼容 | 旧 `SkillResonanceService` 流量在兼容窗口内由 8002/网关承接，不落到 8004 |
| A-09 | 个人掉落 | 4 人同 Run 的 `GetLootSnapshot(run_id, steam_id)` 只含本人掉落；`drop_uid` 含 `steam_id`；拾取他人掉落返回 `DROP_NOT_ELIGIBLE`；共享奖励全队一份 |
| A-10 | 绑定与塔门碎片 | 塔之石/碎片/消耗品/塔门碎片入库即 `bound=true`；同一玩家同一塔门重复获得按配置折算并写 `GATE_SHARD_CONVERTED`；跨塔使用返回 `GATE_SHARD_MISMATCH` |
| A-11 | 邮件 | 附件 30 天过期；过期领取返回 `MAIL_EXPIRED` 且不入库；`ClaimMail` 重复 10 次不重复发放；背包满返回 `INVENTORY_FULL` 且邮件保持未领取 |
| A-12 | 外观边界 | `GetInventory`/`CommitRunDrops` 不出现 `COSMETIC`；8004 无 Steam Inventory 调用；外观发放/撤销只由 8006 完成 |
| A-13 | P-14 档位与保底 | 蓝整石 300bp、紫 120bp；金/红快照无 `TOWER_STONE` entry；伪造金红整石结算返回 `WHOLE_STONE_FORBIDDEN`；整石保底只在蓝/紫触发，金/红只产碎片；两池计数互不影响 |
| A-14 | 三类材料 | 材料页独立且不占 20/100 格；堆叠 999；突破扣减 2/3 交替、必成；秘典每层 ≤1；赛季材料 20/5，到期作废且提前 7 天邮件 |
| A-15 | 材料扣减原子性 | `ConsumeItems` 并发 50 次只成功一次；不足全失败；8001/8002 不得直接写 `item_instance` |

---

## 7. 明确不做

- 本文不修改 `item.proto`、不修改 `schema.sql`、不修改 8004 代码；
- 不在本文定义具体 DDL、索引与迁移脚本；
- 不在本文展开 UI 背包/装备交互；
- 不改变 8004 端口与 D-V2-8004 决策；**不把外观纳入 8004**（D-V2-8006：外观归 8006）。

---

## 8. 契约增量清单（分级）

> 覆盖三处边界：塔前匹配（8003）、举报/拉黑（8008+8003）、三类材料（8004）。**只提方案，不改契约与代码。**

### 8.1 无需变更

| 项 | 说明 |
| --- | --- |
| 8 个业务进程与端口 | 匹配放 8003 进程内、举报放 8008，均不新增进程/端口 |
| 8003 Run/DS 分配/票据 | 匹配成功后复用现有 Run 编排与 `AllocationPort` |
| 8004 `GetInventory`/`UseItem`/`CommitRunDrops` | 语义不变；材料页用 `category`/`container` 过滤，不新开分页 RPC |
| P-14 掉率数值 | 属掉落表配置，随 `content_version` 冻结，不进 proto 常量 |
| 既有绑定/唯一约束 | 材料沿用 `bound=true`；塔门碎片唯一键不变 |

### 8.2 加字段 / 加枚举

| 契约 | 增量 | 兼容性 |
| --- | --- | --- |
| `item.proto` | `ItemType` 加 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL` | 枚举追加，旧值不变 |
| `item.proto` | `ItemStack` 加 `container`、`season_id`、`expires_at` | 加法 |
| `item.proto` | `GetInventoryRequest` 加 `category`、`container` | 加法；空值=旧行为 |
| `item.proto` | `LootEntry` 加 `tier`、`whole_stone_rate_bp`、`whole_stone_allowed`、`pity_pool` 与 `floor_cap` | 加法；字段 5–9 |
| `tower_climb.proto` | 新增 `service MatchmakingService` 与 `MatchTicket`、`MatchFound`、`MatchmakingRestriction`、`BlockEntry` | 新 service/消息；同 8003 端口 |
| `anti_cheat.proto` | 新增 `ReportTicket`、`ReportEvidenceRef` | 新消息 |
| `tower_climb.proto` | 结算/检查点不新增字段（材料走 8004） | 无变更 |

### 8.3 加 RPC

| 服务 | RPC | 级别 | 说明 |
| --- | --- | --- | --- |
| 8004 | `ConsumeItems` | **P0（第 17 个 P0）** | 批量原子扣减；`ConsumeReason` 三值；仅 8001/8002 内部调用 |
| 8004 | `GetMailbox`/`ClaimMail`/`RevokeMail`/`GetTowerGateStatus`/`UnlockTowerGate` | P0（§2.3 #13–17） | 邮件与塔门；见 003 迁移 |
| 8003 | `CreateMatchTicket`/`CancelMatchTicket`/`GetMatchStatus`/`RespondMatchFound` | P0 | 塔前匹配；`MatchmakingService` 同进程同端口；DLC/无限塔返回 `MATCH_NOT_ALLOWED` |
| 8003 | `BlockPlayer`/`UnblockPlayer`/`GetBlocklist` | P0 | 拉黑；匹配/邀请生效 |
| 8008 | `SubmitReport`/`GetReportStatus`/`SubmitAppeal` | P0 | 举报受理、状态、7 天申诉 |
| 8001 | `Breakthrough` | P0（8001 侧） | 校验突破点（60/70/80/90/100/110，共 6 次，60→120）与必成，调 8004 `ConsumeItems` |
| 8002 | `UnlockVariant` | P0（8002 侧） | 校验变体，调 8004 `ConsumeItems` |

### 8.4 改表（只增列/新增表，不改既有列语义）

| 表 | 变更 | 归属 |
| --- | --- | --- |
| `item_instance` | 加 `container`、`season_id`、`expires_at` + `(expires_at)` 索引 | 8004 |
| `item_mail` | 新增表；`expires_at` 30 天 | 8004 |
| `mail_attachment` | 新增表；`expires_at` 独立过期、`granted_instance_id` | 8004 |
| `tower_gate_unlock` | 新增表；复合主键 `(steam_id, tower_id, gate_id)` | 8004 |
| `player_breakthrough` | 新增表 | 8001 |
| `skill_variant_unlock` | 新增表 | 8002 |
| `season_material_grant` | 新增表 | 8005 |
| `player_blocklist` | 新增表 | 8003 |
| `matchmaking_restriction` | 新增表 | 8008 写 / 8003 读 |
| `report_ticket` | 新增表 | 8008 |
| `report_evidence` | 新增表 | 8008 |

### 8.5 与现有约束的冲突点

| # | 冲突点 | 结论 |
| --- | --- | --- |
| C-1 | 8004 P0 从 16 增至 17 | 仅新增 `ConsumeItems`，其余不变；不改变 8004 服务身份与端口 |
| C-2 | 8003 同时承载匹配与 Run | 同进程不同 service；队列不直连 DS；按 §2.2 拆分触发条件评估 8009 |
| C-3 | 8008 既做审计又做举报 | 8008 只写冷却与举报表，不写队列/Party；拉黑归 8003；不进入战斗热路径 |
| C-4 | 邮件 30 天 vs 赛季材料到期 | 两套过期独立：`MAIL_EXPIRED` 与 `SEASON_MATERIAL_EXPIRED`，互不折算 |
| C-5 | 材料页“不占 20/100 格” | 用 `container=MATERIAL` 独立容量；`GetInventory` 分页按容器隔离，不计入背包上限 |
| C-6 | 突破“必成”与跨服务扣减 | 8001 判定必成、8004 原子扣减；失败回滚 8001 状态；幂等键 `(steam_id, breakthrough_point)` |
| C-7 | 秘典“每层最多 1 本”与个人掉落 | 秘典走 `TEAM` + `floor_cap=1`，不进入 PERSONAL 每人独立 roll；与 P-14 规则不冲突 |

---

## 9. 实际 proto 对照表（v1.5）

> 对照基准：`origin/trae/agent-73464e69d090190b`（2026-12-22 10:02）的 `Server/Common/proto/item.proto`、`tower_climb.proto`、`skill_system.proto`、`character_growth.proto`、`anti_cheat.proto`，以及 `DataLayer/MySQL/migrations/001_item_service_v2.sql`、`002_v2_contract_increment.sql`、`003_item_mail_tower_gate.sql`。`main` 尚未合入，本节以该分支为“实际 proto”。

### 9.1 对齐结论

| # | 核对点 | 实际 proto | 结论 |
| --- | --- | --- | --- |
| 1 | `ItemType` 三个新值 | `5 HEART_CORE`、`6 SKILL_TOME`、`7 SEASON_MATERIAL`，旧 0–4 未变 | **完全对齐**，清单写死 5/6/7 |
| 2 | `ItemStack` 字段 | 9 个字段，编号 1–9 | **完全对齐**，清单写死 9 字段；其余列入后续候选 |
| 3 | 材料堆叠语义 | 字段已具备，但 proto 注释仍写“逐实例 count=1” | **语义已改定为单实例堆叠 999、count 真实、按 `instance_id + count` 扣**；需改 proto 注释，不改字段 |
| 4 | 匹配 | `MatchmakingService` 独立、`RespondMatchFound`、票据 4 字段、`party_size` 1–4 | **完全对齐** |
| 5 | 邮件/塔门 | 5 个 RPC + 003 三张表 | **完全对齐** |
| 6 | P-14 掉落 | `LootEntry` 四字段已落地 | **完全对齐** |
| 7 | `ConsumeReason` | 三值枚举已落地 | **完全对齐** |
| 8 | `stacks=6` 双视图 | 旧字段不改、新字段承载 | **认可，语义见 §9.4** |

### 9.2 枚举与字段编号

| 项 | 清单口径 | 实际 proto | 判定 |
| --- | --- | --- | --- |
| `ItemType` 旧值 | 未列具体序号 | `0 UNSPECIFIED`、`1 CONSUMABLE`、`2 EQUIPMENT`、`3 MATERIAL`、`4 CURRENCY` | 旧值保持不变，符合追加原则 |
| `ItemType` 新值 | 只写 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL` | `5 HEART_CORE`、`6 SKILL_TOME`、`7 SEASON_MATERIAL` | **已固化 5/6/7** |
| `ItemContainer` | `BAG`/`MATERIAL` 两类 | `0 UNSPECIFIED`、`1 CONSUMABLE`、`2 WAREHOUSE`、`3 MATERIAL` | **一致**；`MATERIAL=3` 与迁移 `container TINYINT` 一致 |
| `ItemStack` | 9 个字段（写死） | 9 个字段，编号 1–9 | **一致**；字段集见 §9.3 |
| `GetInventoryRequest` | `category`、`container` | `category=4`（`ItemType`）、`container=5`（`ItemContainer`） | **一致** |
| `GetInventoryResponse` | `items[]` 保留 + 新增堆叠视图 | `items=2` 保留，`stacks=6` 新增 | **一致**，语义见 §9.4 |
| `LootEntry` | 加 `floor_cap` 与 P-14 四字段 | `item_id=1`、`weight=2`、`min_count=3`、`max_count=4`、`floor_cap=5`、`tier=6`、`whole_stone_rate_bp=7`、`whole_stone_allowed=8`、`pity_pool=9` | **一致**，语义见 §9.5 |
| `GenerateFloorResponse` | 加 `loot_table` | `loot_table=9`（原 1–8 未动） | **一致** |
| `ConsumeItems` | P0 第 17 个；上下文用枚举 | 请求 `steam_id/items[]/reason(ConsumeReason)/idempotency_key`；响应 `error_code/result_sig/replayed` | **一致**；`ConsumeReason` 三值见 §9.3 |

### 9.3 `ItemStack` 字段集与材料语义

实际字段与编号（写死，不再增删）：

| 编号 | 字段 | 说明 |
| --- | --- | --- |
| 1 | `instance_id` | 代表**当前这一堆**；同 `item_id` 可有多堆（不同赛季/过期时间） |
| 2 | `item_id` | 道具定义 id |
| 3 | `item_type` | 由道具配置派生，不是 `item_instance` 表列 |
| 4 | `count` | **真实堆叠数量**，材料容器最大 **999**；不再是恒为 1 |
| 5 | `bound` | 全绑定物品恒为 true |
| 6 | `container` | 消耗品/仓库/材料 |
| 7 | `season_id` | 仅赛季材料非空 |
| 8 | `expires_at` | 仅赛季材料非空；与邮件过期独立 |
| 9 | `acquired_at` | 首次获得时间 |

**材料堆叠语义（最终定稿）**：

1. 单个材料实例可堆叠 **999**；`ItemStack.count` 返回真实数量，不再逐实例返回 `count=1`；
2. 同一 `item_id` 若存在不同 `season_id`/`expires_at`，拆成不同堆（不同 `instance_id`），不得合并；
3. `GetInventory` 返回真实 `count`，前端直接显示，不再二次合并；
4. `ConsumeItems` 按 **`instance_id + count`** 扣减；`count` 不得超过该实例当前数量，扣到 0 删除实例；
5. `item.proto` 现有注释“材料逐实例返回、count 恒为 1”**作废**，服务端需改注释；字段与编号不变，本轮不改 proto。

**后续候选，本轮不做**：`quality`、`loot_scope`、`owner_steam_id`、`gate_id`、`source`、`run_id`、`drop_uid`、`state`、`created_at`、`updated_at`。这些字段不预留字段号；将来需要时从 10 起追加，且必须单独评审。

**`ConsumeReason` 三值**：

| 值 | 含义 | 约束 |
| --- | --- | --- |
| `0 UNSPECIFIED` | 未指定 | 服务端拒绝 |
| `1 BREAKTHROUGH` | 等级上限突破 | 8001 调用；必成 |
| `2 VARIANT_UNLOCK` | 技能变体解锁 | 8002 调用；每变体 1 本秘典 |
| `3 OTHER` | 其他 | 需运营白名单，默认拒绝 |

### 9.4 `GetInventory` 双视图语义

`stacks=6` 的做法**认可**：proto3 旧客户端会忽略未知字段，旧字段 `items=2` 不改语义，回滚安全；不需要新 RPC。

实现按以下 4 条语义执行：

1. **分页归属**：`offset/limit` 只作用于当前视图；`container=MATERIAL` 或 `category` 指定材料时，分页作用于 `stacks`；不指定时作用于 `items`。不要对两个数组同时截断。
2. **`total` 口径**：`total` 表示当前过滤条件下的条目数；材料/消耗品为堆叠数，装备为实例数。响应中必须与 `items`/`stacks` 的选取一致。
3. **双数组边界**：`items` 只返回可装备/唯一实例，`stacks` 只返回可堆叠物；同一对象不要同时出现在两个数组，避免客户端重复计数。
4. **容量归属**：`used_slots/capacity` 在 `container=MATERIAL` 时表示材料容器，不表示消耗品 20 格/仓库 100 格；若前端需要同时展示三类容量，再增 `material_used_slots=7`/`material_capacity=8`（加法，不改旧字段）。

旧客户端回退规则：`stacks` 为空时按 `items` 渲染；新客户端优先 `stacks`，装备页仍用 `items`。

### 9.5 掉落字段与 P-14

`LootEntry` 已按 P-14 落地 4 个字段（编号 6–9），与 `floor_cap=5` 并存：

| 字段 | 编号 | 语义 | 校验 |
| --- | --- | --- | --- |
| `tier` | 6 | 品质档位：1=白、2=绿、3=蓝、4=紫、5=金、6=红 | 超出 1–6 拒绝发布 |
| `whole_stone_rate_bp` | 7 | 整石掉率，**万分比**：300=3%、120=1.2%、10000=100% | 金/红必须为 0 |
| `whole_stone_allowed` | 8 | 是否允许产整石 | **金/红固定 false**；金/红 entry 引用 `TOWER_STONE` 直接拒绝 |
| `pity_pool` | 9 | 保底池：蓝 `BLUE_PITY`、紫 `PURPLE_PITY`；空串不进保底 | 金/红不得进入整石保底池；蓝紫分池独立计数 |

执行口径：

- 蓝 `whole_stone_rate_bp=300`、紫 `120`、金/红 `0` 且 `whole_stone_allowed=false`；
- 金/红只出 `TOWER_STONE_SHARD`，不存在整石掉落路径；
- 个人保底只作用于可掉整石的蓝/紫档位，金/红走碎片保底；
- DS 只读 `loot_table` 即可执行“金/红不得出整石”，不再需要 8003 另发 `tier_rules`。

### 9.6 匹配 service、命名与字段

实际已按上轮结论落地：

| 项 | 实际 proto | 结论 |
| --- | --- | --- |
| Service | `service MatchmakingService`，与 `TowerClimbService` 同进程同端口 8003 | **符合**“不新增第 9 进程” |
| 创建 | `CreateMatchTicket` | 接受 |
| 取消 | `CancelMatchTicket` | 接受 |
| 查询 | `GetMatchStatus` | 一致 |
| 应答 | `RespondMatchFound`，`accepted=false` 表示拒绝 | **定名完成** |
| `party_size` | 1–4 自选，满员才开 | **注释已改，符合已定行为** |
| 票据字段 | `CreateMatchTicketRequest`：`tower_id=6`、`start_floor=7`、`mode=8`、`party_id=9`；`MatchTicket`：`tower_id=10`、`start_floor=11`、`mode=12`、`party_id=13` | **4 字段已补齐** |
| 模式 | `mode=8/12`：0 普通、1 赛季无限、2 自定义 | 可用于 DLC/无限塔拒绝入队 |

`MatchFound` 仍不直连 DS，由 Run 侧消费；`RespondMatchFoundResponse` 返回 `run_id`，可用于确认后的 Run 绑定。

**仍需实现**：4 个匹配 RPC 当前均返回 `UNIMPLEMENTED`，按 R3（M14）落地；`MatchTicket.status` 仍为 `uint32`，可后续换 `enum MatchStatus`，不阻塞。

### 9.7 19 个已注册但 UNIMPLEMENTED 的 RPC

> 统计口径：跨 5 个服务的 **V2 新增 RPC**，均已注册、均返回 `UNIMPLEMENTED`；不含 8004 已实现的 13 个旧 RPC（6 读 + 5 写 + 2 运维）。`item.proto` 头注释写“既有 16 个 RPC”，按 service 定义实际为 **20 个**，建议改注释，不改 service。

| 轮次 | 服务 | RPC | 级别 | 当前状态 | 说明 |
| --- | --- | --- | --- | --- | --- |
| R1（M11 前半） | 8004 | `GetMailbox` | P0 | UNIMPLEMENTED | 邮件列表；30 天过期 |
| R1 | 8004 | `ClaimMail` | P0 | UNIMPLEMENTED | 领取全有或全无 |
| R1 | 8004 | `RevokeMail` | P0 | UNIMPLEMENTED | 仅未领取可撤回 |
| R1 | 8004 | `GetTowerGateStatus` | P0 | UNIMPLEMENTED | 塔门状态 |
| R1 | 8004 | `UnlockTowerGate` | P0 | UNIMPLEMENTED | 碎片校验 + 解锁 |
| R2（M11 后半） | 8004 | `ConsumeItems` | P0 | UNIMPLEMENTED | 按 `instance_id + count` 原子扣减 |
| R2 | 8001 | `Breakthrough` | P0 | UNIMPLEMENTED | 突破必成；调 8004 |
| R2 | 8002 | `UnlockVariant` | P0 | UNIMPLEMENTED | 变体解锁；调 8004 |
| R3（M14） | 8003 | `CreateMatchTicket` | P0 | UNIMPLEMENTED | 塔前匹配入队 |
| R3 | 8003 | `CancelMatchTicket` | P0 | UNIMPLEMENTED | 取消票据 |
| R3 | 8003 | `GetMatchStatus` | P0 | UNIMPLEMENTED | 查询状态 |
| R3 | 8003 | `RespondMatchFound` | P0 | UNIMPLEMENTED | `accepted=false` 拒绝 |
| R4（M15） | 8008 | `SubmitReport` | P0 | UNIMPLEMENTED | 三入口统一受理 |
| R4 | 8008 | `GetReportStatus` | P0 | UNIMPLEMENTED | 举报状态 |
| R4 | 8008 | `SubmitAppeal` | P0 | UNIMPLEMENTED | 7 天申诉 |
| R4 | 8003 | `BlockPlayer` | P0 | UNIMPLEMENTED | 拉黑 |
| R4 | 8003 | `UnblockPlayer` | P0 | UNIMPLEMENTED | 取消拉黑 |
| R4 | 8003 | `GetBlocklist` | P0 | UNIMPLEMENTED | 拉黑列表 |
| R5（P1） | 8004 | `UseItem` | P1 | UNIMPLEMENTED | 首期可关闭 |

> 合计 **19 个**：P0 18 个、P1 1 个。8004 自身 20 个 RPC 中，13 个已实现、7 个未实现（5 个 R1 + `ConsumeItems` + `UseItem`）。

`ConsumeItems` 字段与本清单的差异已收口：

| 项 | 实际 proto | 结论 |
| --- | --- | --- |
| 请求条目 | `instance_id`/`item_id`/`count` | 按实例 + 数量扣减，符合最终语义 |
| 上下文 | `reason` 为 `ConsumeReason` 枚举 | 三值固定，`OTHER` 需白名单 |
| 响应 | `result_sig`/`replayed` | 内部调用够用；客户端不直连 |

### 9.8 状态与下一步

**契约侧已全部完成**：`ItemType` 5/6/7、`ItemStack` 9 字段、材料最终语义、`MatchmakingService`/`RespondMatchFound`/票据 4 字段、邮件/塔门 5 RPC、003 三表、`LootEntry` 4 字段、`ConsumeReason` 三值，均无需再改字段；仅 `item.proto` 的材料注释需同步改。

**实现侧剩余**：

| 轮次 | 内容 | 完成判据 |
| --- | --- | --- |
| R1 | 邮件与塔门 5 RPC | `item_mail`/`mail_attachment`/`tower_gate_unlock` 读写闭环；过期与领取幂等通过 |
| R2 | `ConsumeItems` + `Breakthrough` + `UnlockVariant` | 按实例扣减；不足全失败；突破必成；变体唯一 |
| R3 | 匹配 4 RPC | `MatchmakingService` 可入队/取消/查询/应答；Redis lease 与重启恢复通过 |
| R4 | 举报 3 RPC + 拉黑 3 RPC | 三入口受理；自动冷却只覆盖挂机/掉线；拉黑影响匹配/邀请 |
| R5 | `UseItem` | 首期可继续关闭，但必须返回结构化错误码 |

**文档同步（待做）**：联机增补 §2.3.1/§6.2 与 V2 §2.1/§4 中仍有 `EnqueueMatch`/`CancelMatch`/`ExtendMatch`，需改为 `CreateMatchTicket`/`CancelMatchTicket`/`GetMatchStatus`/`RespondMatchFound`；本清单已按实际名更新。

### 9.9 003 迁移表结构

| 表 | 关键列 | 约束/索引 |
| --- | --- | --- |
| `item_mail` | `mail_id`、`steam_id`、`sender`、`title`、`body`、`mail_type`、`claimed`、`revoked`、`idempotency_key`、`created_at`、`expires_at`、`claimed_at` | PK `mail_id`；`(steam_id, created_at)`、`expires_at` 索引；`expires_at = created_at + 30d` |
| `mail_attachment` | `attachment_id`、`mail_id`、`item_id`、`count`、`bound`、`container`、`season_id`、`expires_at`、`granted_instance_id`、`created_at` | PK `attachment_id`；`mail_id` 索引；`expires_at` **独立过期**，不随邮件折算 |
| `tower_gate_unlock` | `steam_id`、`tower_id`、`gate_id`、`current_fragments`、`required_fragments`、`unlocked`、`unlocked_at`、`updated_at` | **复合 PK `(steam_id, tower_id, gate_id)`**；碎片唯一键与之一致 |

> 三张表均由 003 迁移创建，`CREATE TABLE IF NOT EXISTS`，不改 `schema.sql` 与既有表；邮件正文 `body` 只落服务端，客户端列表用 `MailSummary` 不返回正文。

### 9.10 三项待确认项的结论

| # | 待确认项 | 结论 | 落地方式 |
| --- | --- | --- | --- |
| 1 | 材料容器容量（实现当前按 200 堆） | **确认 200 堆**，配置化 `material_capacity=200`；单堆上限 999，总容量约 19.98 万件，足够心核/秘典/赛季材料 | 不新增字段；`GetInventory` 在 `container=MATERIAL` 时用 `used_slots/capacity` 返回材料容器占用/上限；80% 告警，满返回 `INVENTORY_FULL`；后续扩容只改配置 |
| 2 | `GrantByMail` 是否改走邮件 | **是**：运营/赛季/补偿发奖一律先建邮件，不直接写 `item_instance`；领取由 `ClaimMail` 产生实例。Run 掉落仍走 `CommitRunDrops`；`AdminGrantItem` 只保留紧急直发并强制审计 | 邮件 30 天从**创建**时起算；附件独立过期。当前 proto 的 `GrantByMailResponse.granted_instance_ids` 与“只建邮件”冲突，建议增量：加 `mail_id=5`、`attachment_count=6`，旧字段保留但恒为空；本轮不改 proto |
| 3 | `inventory_version` 初始值与 0 的含义 | **初始值 1**（不是 0）；**0 = 不校验/未提供**，只允许读接口与内部对账使用；任何写路径必须带 ≥1 的版本，0 不得作为绕过乐观锁的通行证 | 当前 proto 无 `inventory_version` 字段，写入用 per-instance `expected_version`；本结论作为服务内部约束与后续字段语义，不新增 proto 字段。若后续加字段，建议用 7，缺省 0 仅读 |

> 以上三项均为结论，不涉及本轮代码/proto/schema 修改；第 2 项若采纳，需在合并前做一次 proto 增量（仅加 `mail_id`/`attachment_count`，不删旧字段）。

---

## 10. 参考

- 《V2 服务边界文档》v1.5：D-V2-8004、D-V2-8006、D-MM-01、D-V2-8008-01、§2、§5。
- 《概要设计增补：4 人联机爬塔与赛季无限塔层》v1.10：§2.3.1、§3.4、§3.8.3、§3.8.7、§5.2、§5.7、§5.8、§6.2、§6.3、§6.5 M11–M15。
- 《概要设计增补：地图生成模块与工程质量体系接入》v1.7：§1.6、§3.4。
- 实际 proto：`origin/trae/agent-73464e69d090190b` 的 `Server/Common/proto/item.proto`、`tower_climb.proto`、`skill_system.proto`、`character_growth.proto`、`anti_cheat.proto`；迁移 `DataLayer/MySQL/migrations/001_item_service_v2.sql`、`002_v2_contract_increment.sql`、`003_item_mail_tower_gate.sql`。

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：V2 权威 RPC 与字段清单、与 5 RPC 骨架的差异、服务端下一步核对项 | 架构 |
| v1.1 | 2026-12-21 | 道具与经济收口：覆盖塔之石/碎片/消耗品/塔门碎片/邮件/流水；联机个人掉落快照；全绑定与塔门碎片唯一约束；邮件 30 天过期；明确外观归 8006。RPC 增至 16 个 P0；补 D-17–D-21、A-09–A-12。不改代码/proto/schema | 架构 |
| v1.2 | 2026-12-21 | 对齐 **P-14**：蓝整石 300bp、紫 120bp，金/红整石=0 且无整石掉落路径；`LootEntry`/新增 `TierRule` 字段；`WHOLE_STONE_PITY`/`SHARD_PITY` 分池；补 P0 校验项与 A-13。不改代码/proto/schema | 架构 |
| v1.3 | 2026-12-21 | 三处边界对齐：塔前匹配（8003）、举报/拉黑（8008+8003）、三类材料（8004）；P0 增至 17（`ConsumeItems`）；新增 §8 契约增量清单（无需变更/加字段/加 RPC/改表）与 C-1–C-7 冲突点；补 D-22–D-24、A-14–A-15。不改代码/proto/schema | 架构 |
| v1.4 | 2026-12-22 | **与实际 proto 对齐**（`origin/trae/agent-73464e69d090190b`）：`ItemType` 5/6/7、`ItemContainer` 0–3、`ItemStack` 1–9 均不用改；`GetInventory` `stacks=6` 认可并补 4 条语义；匹配 RPC 以实际命名为准，建议 `ConfirmMatchFound`→`RespondMatchFound` 并补 `tower_id/start_floor/mode/party_id`；确认邮件/塔门 5 个 P0 未落地、P-14 档位字段未入 `LootEntry`；新增 §9 实际 proto 对照表；§8 子节编号修正为 8.1–8.5 | 架构 |
| v1.5 | 2026-12-22 | **与实际 proto 完全对齐**（10:02 版本）：`ItemType` 固化 5/6/7；`ItemStack` 写死 9 字段，其余列后续候选本轮不做；材料语义 A（逐实例 `count=1`、前端合并、按 `instance_id` 扣）；`MatchmakingService`/`RespondMatchFound`/票据 4 字段/`party_size` 1–4；邮件 5 RPC + 003 三表（`item_mail`/`mail_attachment`/`tower_gate_unlock` 复合主键）；`LootEntry` 四字段语义；`ConsumeReason` 三值；新增 §9.7“19 个已注册 UNIMPLEMENTED RPC”状态表（18 P0 + 1 P1，R1–R5）。不改代码/proto | 架构 |
| v1.6 | 2026-12-22 | **材料语义改定稿**：单实例堆叠 999、`GetInventory` 返回真实 `count`、`ConsumeItems` 按 `instance_id + count` 扣；v1.5 的“逐实例 count=1”作废，proto 字段不变、注释待改。新增 §9.10 三项结论：材料容器 200 堆（配置化）、`GrantByMail` 改为只建邮件（领取走 `ClaimMail`）、`inventory_version` 初始 1 且 0 仅表示读/不校验。不改代码/proto/schema | 架构 |
| v1.7 | 2026-12-24 | 塔门归属口径落文：按 `tower_id` 映射、配置表驱动，8004 校验 `gate_id` 属于该塔，不属于返回 `GATE_SHARD_MISMATCH`；两个塔门 RPC 已带 `tower_id`/`gate_id`，**proto 不动**（V2 服务边界 §2.6） | 架构 |
| v1.8 | 2026-12-24 | 落地口径补齐：新增 **`GATE_NOT_OWNED_BY_TOWER(-44)`**——解锁时按 `tower_id` 查配置门号，`gate_id` 与映射不一致或该塔未收录即返回，**不落库、不扣碎片**；`GATE_SHARD_MISMATCH(-21)` 收敛为“碎片实例与目标塔门不符/跨塔使用”；§2.3 的 `UnlockTowerGate` 与 §3.2/§3.3/D-19 同步 | 架构 |
