# 《无尽之塔》Steam发布版 - ItemService 8004 契约核对清单

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.4 |
| 日期 | 2026-12-22 |
| 状态 | 核对清单（已与实际 proto 对齐；不改代码） |
| 基线 | 《V2 服务边界文档》v1.5（D-V2-8004 / D-V2-8006 / D-MM-01 / D-V2-8008-01）、联机增补 v1.10 §3.8/§5.2/§5.8/§6.2、`DataLayer/MySQL/schema.sql` |
| 实际 proto | `origin/trae/agent-73464e69d090190b`（2026-12-22 09:51）：`item.proto`、`tower_climb.proto`、`skill_system.proto`、`character_growth.proto`、`anti_cheat.proto`；`main` 尚未合入，以该分支为实际契约 |
| 当前骨架 | 8004 `ItemService` 已从 5 个 RPC 扩到 **15 个**：6 读 + 5 写 + 2 运维 + `ConsumeItems` + `UseItem`；`ItemType`/`ItemContainer`/`ItemStack`/`ConsumeItems` 已落地；邮件读/领/撤与塔门 5 个 P0 尚未落地 |
| 覆盖范围 | 塔之石、塔之石碎片、消耗品、塔门碎片、邮件与道具流水；**不含外观**（外观归 8006 `CosmeticService`，见 V2 文档 D-V2-8006） |

---

## 1. 结论

实际 proto 已从 5 个 RPC 骨架扩到 **15 个 RPC**，V2 的读、装备、快照、结算、运维与 `ConsumeItems` 主链已落地；`AddItem`/`RemoveItem` 已被 `AdminGrantItem`/`AdminRemoveItem` 取代，符合清单 §2.4 的降级要求。

**仍未落地的 P0**：`GetMailbox`、`ClaimMail`、`RevokeMail`、`GetTowerGateStatus`、`UnlockTowerGate` 共 5 个；当前只有 `GrantByMail`（只发不收），`tower_gate_unlock`/`item_mail`/`mail_attachment` 表也不在 001/002 迁移中。因此清单的“17 个 P0”实际为 **12 个 P0 已落地 + 5 个待落地**。

服务端下一步：

1. 先按 §9 改 1 个匹配 RPC 名并补 4 个票据字段（合并前成本最低）；
2. 补邮件读/领/撤与塔门 2 个 RPC + 3 张表；
3. 明确 `ItemStack` 聚合堆叠与 `ConsumeItems.instance_id` 的对应关系，再实现材料页；
4. 明确 P-14 档位规则由 `LootEntry` 承载还是由 8003 单独下发 `tier_rules`。

---

## 2. V2 权威 RPC 清单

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
| 13 | `GetMailbox` | 客户端（经网关） | `steam_id`、`state`（未读/未领/全部）、`cursor`、`limit` | `error_code`、`mails[]`、`next_cursor`、`unread_count` | 只读列表；返回 `expire_at` 供倒计时 |
| 14 | `ClaimMail` | 客户端（经网关） | `steam_id`、`mail_id`、`idempotency_key` | `error_code`、`granted_items[]`、`inventory_version` | **全有或全无**；背包满返回 `INVENTORY_FULL`，邮件保持未领取 |
| 15 | `RevokeMail` | 运营 | `steam_id`、`mail_id`、`reason`、`operator_id`、`idempotency_key` | `error_code`、`revoked` | 仅未领取可撤回；已领取只能走补偿 |
| 16 | `GetTowerGateStatus` | 客户端/8003 | `steam_id`、`tower_id` | `error_code`、`gates[]`（`gate_id`、`unlocked`、`shard_instance_id`） | 塔门开启状态 |
| 17 | `UnlockTowerGate` | 客户端（经网关） | `steam_id`、`tower_id`、`gate_id`、`shard_instance_id`、`idempotency_key` | `error_code`、`gate`、`consumed` | 校验碎片归属与 `gate_id`；写 `tower_gate_unlock`；幂等 |
| 18 | `ConsumeItems` | 8001/8002（内部） | `steam_id`、`items[]`（`item_id`/`count`/`item_type`）、`context`（`BREAKTHROUGH`/`VARIANT_UNLOCK`）、`idempotency_key` | `error_code`、`consumed[]`、`inventory_version` | **批量原子扣减**；供突破/变体解锁；不做客户端调用；不足则全失败 |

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
| `ItemStack` | `instance_id`、`item_id`、`item_type`、`count`、`quality`、`container`、`season_id`、`expires_at`、`bound`、`loot_scope`、`owner_steam_id`、`gate_id`、`source`、`run_id`、`drop_uid`、`state`、`created_at`、`updated_at` | `container` 区分 `BAG`/`MATERIAL`；`expires_at` 仅赛季材料非空；`(run_id, drop_uid)` 唯一 |
| `ItemMeta` | `item_id`、`name_key`、`item_type`、`max_stack`、`tradable`、`bound_on_pickup`、`content_version` | 静态定义；材料 `max_stack=999`；游戏内道具 `tradable` 恒为 false |
| `ItemFilter` | `item_type`、`bound`、`source`、`state` | 全部可选；空=不过滤 |
| `PageRequest` | `offset`、`limit`、`cursor` | `limit` 上限建议 100；游标优先 |
| `EquippedSlot` | `slot`、`instance_id`、`item_id` | `slot` 为枚举；同一实例不能占多个槽 |
| `Loadout` | `slots[]`、`loadout_version` | 版本号用于乐观锁 |
| `LootEntry` | `item_id`、`min_count`、`max_count`、`weight`、`rarity`、`tier`、`whole_stone_rate_bp`、`whole_stone_allowed`、`pity_pool`、`bound`、`loot_scope` | 来自不可变快照；**金/红 `whole_stone_allowed=false`，不得引用 `TOWER_STONE`** |
| `TierRule` | `tier`、`whole_stone_rate_bp`、`whole_stone_allowed`、`pity_pool`、`pity_threshold`、`shard_item_id` | P-14：蓝 300bp、紫 120bp、金/红 0 且禁止整石 |
| `FloorCheckpoint` | `floor_index`、`cleared_at`、`elapsed_ms`、`digest` | 与 8003 检查点一致 |
| `PickupEvent` | `drop_uid`、`floor_index`、`source_uid`、`item_id`、`owner_steam_id`、`loot_scope`、`picked_at` | 只接受已拾取事件；`owner_steam_id` 必填且与 `drop_uid` 内 `steam_id` 一致 |
| `GrantedItem` | `instance_id`、`item_id`、`count`、`drop_uid` | 结算回执 |
| `LedgerEntry` | `ledger_id`、`change_type`、`instance_id`、`item_id`、`delta`、`ref`、`created_at` | 只追加，不修改；新增 `MAIL_EXPIRED`/`GATE_SHARD_CONVERTED` |
| `ItemContext` | `run_id`、`floor_index`、`source` | 使用/消耗上下文 |
| `Mail` | `mail_id`、`steam_id`、`title_key`、`body_key`、`source`、`state`、`created_at`、`expire_at`、`attachments[]` | `expire_at = created_at + 30d`；过期不可领取 |
| `MailAttachment` | `seq`、`item_id`、`count`、`bound`、`state`、`granted_instance_id` | 领取全有或全无 |
| `TowerGateShard` | `instance_id`、`tower_id`、`gate_id`、`bound` | `(steam_id, tower_id, gate_id)` 唯一；不可堆叠 |
| `TowerGateStatus` | `tower_id`、`gate_id`、`unlocked`、`shard_instance_id`、`unlocked_at` | 与 `tower_gate_unlock` 对应 |

> 本节是**目标字段集**，不是实际 proto。实际 `ItemStack` 只有 1–9（见 §9.3）；`quality`/`loot_scope`/`owner_steam_id`/`gate_id`/`state` 等尚未落地。实际 `LootEntry` 只有 5 个字段，P-14 的 `tier`/`whole_stone_rate_bp`/`whole_stone_allowed`/`pity_pool` 未落地（见 §9.5）。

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
- `gate_id`：仅塔门碎片使用；`(steam_id, tower_id, gate_id)` 唯一；重复获得按配置折算为塔之石碎片并写 `GATE_SHARD_CONVERTED`。
- `expire_at`：邮件附件固定 `created_at + 30d`；`ClaimMail` 在校验时比较服务端时间，过期返回 `MAIL_EXPIRED`。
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
| `GATE_SHARD_MISMATCH` | 塔门碎片与目标 `tower_id`/`gate_id` 不符 | 跨塔使用 |
| `GATE_ALREADY_UNLOCKED` | 塔门已开启 | 重复开门 |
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
| D-19 | 无塔门碎片类型与唯一约束 | 新增 `TOWER_GATE_SHARD`；`(steam_id, tower_id, gate_id)` 唯一 | 重复获得/跨塔复用导致塔门被绕过 | 条件唯一索引 + `GATE_SHARD_MISMATCH` |
| D-20 | 掉落为全队口径 | 联机个人掉落按玩家独立快照 | 同队抢掉落/重复发放 | `loot_scope` + `owner_steam_id` + `drop_uid` 含 `steam_id` |
| D-21 | 无外观边界 | 外观（`COSMETIC`）不得进入 8004 | 8004/8006 双写，资损无法归因 | 契约声明外观归 8006；MP-12 门禁 |
| D-22 | 无三类材料 | `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL` 与独立材料页 | 突破/变体/赛季玩法无载体；材料挤占 20/100 格 | 加枚举 + `container` 字段；`GetInventory` 过滤 |
| D-23 | 无过期模型 | `expires_at` + 过期任务 + 提前 7 天邮件 | 赛季材料永不过期，破坏赛季经济 | 加字段 + 每日任务 + 邮件提醒 |
| D-24 | 无批量原子扣减 | `ConsumeItems`（突破/变体解锁） | 8001/8002 直接改 item 表或多次扣减不一致 | 新增内部 RPC；幂等 + 全有或全无 |

---

## 5. 服务端下一步核对清单

### P0：契约冻结与读路径

- [x] `item.proto` 主链已落地（15 个 RPC，见 §9.7）；**剩余 5 个 P0**（`GetMailbox`/`ClaimMail`/`RevokeMail`/`GetTowerGateStatus`/`UnlockTowerGate`）待补。
- [x] `AddItem`/`RemoveItem` 已由 `AdminGrantItem`/`AdminRemoveItem` 取代，需确认 operator 鉴权与内网限制。
- [ ] 按 §9.6 改 `ConfirmMatchFound` 命名、补票据字段；按 §9.5 决定 P-14 字段落 `LootEntry` 还是 `tier_rules`。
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
| A-01 | RPC 完整性 | §2.1/§2.3 的 17 个 P0 中，已落地 12 个（见 §9.7）；剩余 5 个邮件/塔门 RPC 补齐后，全部返回结构化 `error_code`，无 `UNIMPLEMENTED` |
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
| `item.proto` | `LootEntry` 加 `floor_cap`（秘典每层 ≤1） | 加法 |
| `session.proto` | 新增消息 `MatchTicket`、`MatchFound`、`BlockEntry` | 新消息 |
| `anti_cheat.proto` | 新增消息 `ReportTicket`、`ReportEvidenceRef`、`MatchmakingRestriction` | 新消息 |
| `tower_climb.proto` | 结算/检查点不新增字段（材料走 8004） | 无变更 |

### 8.3 加 RPC

| 服务 | RPC | 级别 | 说明 |
| --- | --- | --- | --- |
| 8004 | `ConsumeItems` | **P0（第 17 个）** | 批量原子扣减；仅 8001/8002 内部调用 |
| 8003 | `CreateMatchTicket`/`CancelMatchTicket`/`GetMatchStatus`/`ConfirmMatchFound`（建议 `RespondMatchFound`） | P0 | 塔前匹配；DLC/无限塔返回 `MATCH_NOT_ALLOWED`；清单旧名 `EnqueueMatch`/`CancelMatch`/`ExtendMatch` 以实际 proto 为准 |
| 8003 | `BlockPlayer`/`UnblockPlayer`/`GetBlocklist` | P0 | 拉黑；匹配/邀请生效 |
| 8008 | `SubmitReport`/`GetReportStatus`/`SubmitAppeal` | P0 | 举报受理、状态、7 天申诉 |
| 8001 | `Breakthrough` | P0（8001 侧） | 校验突破点与必成，调 8004 `ConsumeItems` |
| 8002 | `UnlockVariant` | P0（8002 侧） | 校验变体，调 8004 `ConsumeItems` |

### 8.4 改表（只增列/新增表，不改既有列语义）

| 表 | 变更 | 归属 |
| --- | --- | --- |
| `item_instance` | 加 `container`、`season_id`、`expires_at` + `(expires_at)` 索引 | 8004 |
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

## 9. 实际 proto 对照表（v1.4）

> 对照基准：`origin/trae/agent-73464e69d090190b` 的 `Server/Common/proto/item.proto`、`tower_climb.proto`、`skill_system.proto`、`character_growth.proto`、`anti_cheat.proto`，以及 `DataLayer/MySQL/migrations/001_item_service_v2.sql`、`002_v2_contract_increment.sql`（2026-12-22 09:51）。`main` 尚未合入，本节以该分支为“实际 proto”。

### 9.1 四点裁定

| # | 核对点 | 结论 | 以哪边为准 |
| --- | --- | --- | --- |
| 1 | `ItemType` 三个新值序号 | 实际为 **5/6/7**，旧 0–4 未变；清单只写“追加”未锁序号，**无编号冲突** | **proto 为准**；清单补写 5/6/7 |
| 2 | `ItemStack` 字段编号 | 实际 **1–9** 自洽；清单字段集更大但未给编号，**不构成编号冲突**；缺 `quality`/`gate_id` 等属字段集差异，不是编号差异 | **proto 编号为准**；清单删去或标注“未落地” |
| 3 | 4 个匹配 RPC 命名 | 3 个可接受；`ConfirmMatchFound` 含 `accepted=false`，建议改名 `RespondMatchFound`；且票据缺 4 个必要字段 | **proto 为准，但合并前改名 + 补字段** |
| 4 | `stacks=6` 新视图 | **认可**；需补分页、双数组边界、容量归属、聚合实例 4 条语义，均不改旧字段 | **认可，补文档语义** |

### 9.2 枚举与字段编号

| 项 | 清单口径 | 实际 proto | 判定 |
| --- | --- | --- | --- |
| `ItemType` 旧值 | 未列具体序号 | `0 UNSPECIFIED`、`1 CONSUMABLE`、`2 EQUIPMENT`、`3 MATERIAL`、`4 CURRENCY` | 旧值保持不变，符合追加原则 |
| `ItemType` 新值 | 只写 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL` | `5 HEART_CORE`、`6 SKILL_TOME`、`7 SEASON_MATERIAL` | **一致**；建议清单固化 5/6/7 |
| `ItemContainer` | `BAG`/`MATERIAL` 两类 | `0 UNSPECIFIED`、`1 CONSUMABLE`、`2 WAREHOUSE`、`3 MATERIAL` | **更细，可接受**；`MATERIAL=3` 与迁移 `container TINYINT` 一致 |
| `ItemStack` | 18 个字段，未编号 | 9 个字段，编号 1–9 | 编号自洽；字段集见 §9.3 |
| `GetInventoryRequest` | `category`、`container` | `category=4`（`ItemType`）、`container=5`（`ItemContainer`） | **一致** |
| `GetInventoryResponse` | `items[]` 保留 + 新增堆叠视图 | `items=2` 保留，`stacks=6` 新增 | **一致**，语义见 §9.4 |
| `LootEntry` | 加 `floor_cap` | `item_id=1`、`weight=2`、`min_count=3`、`max_count=4`、`floor_cap=5` | **一致** |
| `GenerateFloorResponse` | 加 `loot_table` | `loot_table=9`（原 1–8 未动） | **一致** |
| `ConsumeItems` | P0 第 17 个 | 已落地；请求 `steam_id/items[]/reason/idempotency_key`，响应 `error_code/result_sig/replayed` | RPC 数量一致；字段弱于清单，见 §9.7 |

### 9.3 `ItemStack` 字段集差异

实际字段与编号：

| 编号 | 字段 | 说明 |
| --- | --- | --- |
| 1 | `instance_id` | 聚合堆叠时语义存疑，见下 |
| 2 | `item_id` | 道具定义 id |
| 3 | `item_type` | 由道具配置派生，不是 `item_instance` 表列 |
| 4 | `count` | 堆叠数量 |
| 5 | `bound` | 全绑定物品恒为 true |
| 6 | `container` | 消耗品/仓库/材料 |
| 7 | `season_id` | 仅赛季材料非空 |
| 8 | `expires_at` | 仅赛季材料非空；与邮件过期独立 |
| 9 | `acquired_at` | 首次获得时间 |

清单中**未落地**的字段：`quality`、`loot_scope`、`owner_steam_id`、`gate_id`、`source`、`run_id`、`drop_uid`、`state`、`created_at`、`updated_at`。

**裁定**：

- 不要求补编号、不重排 1–9；清单以实际编号为准。
- `loot_scope`/`owner_steam_id` 属服务端掉落归属校验，不必暴露给客户端；`run_id`/`drop_uid`/`source` 已在 `ItemInstance` 与 `ItemLedgerEntry` 中，堆叠视图不需要重复。
- `gate_id` 若塔门页要直接展示“这片碎片属于哪座门”，再加 `gate_id=10`；否则用 `GetTowerGateStatus` 返回的 `shard_instance_id` 即可，**当前不阻塞**。
- **必须解决**：`ItemStack.instance_id` 与聚合堆叠的矛盾。若一个材料堆叠聚合了多条 `item_instance`，单个 `instance_id` 无法代表整堆；而 `ConsumeItems` 又按 `instance_id` 扣减。二选一：
  - **A（推荐）**：材料页返回逐实例行（`count=1`，前端自行合并显示），`ConsumeItems` 按 `instance_id` 扣；
  - **B**：`ItemStack` 增 `repeated string instance_ids=10`，`ConsumeItems` 改为按 `item_id + count + container/season_id` 扣减。
  在选定前不要实现材料页的“堆叠 999 + 批量扣减”。

### 9.4 `GetInventory` 双视图语义

`stacks=6` 的做法**认可**：proto3 旧客户端会忽略未知字段，旧字段 `items=2` 不改语义，回滚安全；不需要新 RPC。

需补 4 条文档语义，否则 8004 实现会出现口径分歧：

1. **分页归属**：`offset/limit` 只作用于当前视图；`container=MATERIAL` 或 `category` 指定材料时，分页作用于 `stacks`；不指定时作用于 `items`。不要对两个数组同时截断。
2. **`total` 口径**：`total` 表示当前过滤条件下的条目数；材料/消耗品为堆叠数，装备为实例数。响应中必须与 `items`/`stacks` 的选取一致。
3. **双数组边界**：`items` 只返回可装备/唯一实例，`stacks` 只返回可堆叠物；同一对象不要同时出现在两个数组，避免客户端重复计数。
4. **容量归属**：`used_slots/capacity` 在 `container=MATERIAL` 时表示材料容器，不表示消耗品 20 格/仓库 100 格；若前端需要同时展示三类容量，再增 `material_used_slots=7`/`material_capacity=8`（加法，不改旧字段）。

旧客户端回退规则：`stacks` 为空时按 `items` 渲染；新客户端优先 `stacks`，装备页仍用 `items`。

### 9.5 掉落字段与 P-14

`LootEntry` 实际只有 `item_id/weight/min_count/max_count/floor_cap`，**没有** P-14 的档位字段：

| P-14 需要 | 实际是否承载 | 影响 |
| --- | --- | --- |
| 蓝 300bp / 紫 120bp 整石掉率 | 否 | 只能放内容配置，DS 看不到 |
| `whole_stone_allowed`（金/红=false） | 否 | DS 无法据 `loot_table` 拒绝整石 |
| `pity_pool` / `pity_threshold` | 否 | 分池保底无法由掉落表驱动 |
| `tier`（蓝/紫/金/红） | 否 | 掉落实体无法标注档位 |

**裁定**：`floor_cap` 对齐无误，但 P-14 不能只靠 `LootEntry`。二选一，合并前定：

- **A**：`LootEntry` 追加 `tier=6`、`whole_stone_rate_bp=7`、`whole_stone_allowed=8`、`pity_pool=9`、`pity_threshold=10`；
- **B**：`loot_table` 保持现状，8003 在 `GenerateFloorResponse` 另加 `repeated TierRule tier_rules=10`，DS 同时读两张表。

推荐 **A**：DS 一次读取即可执行“金红不得出整石”，避免两张表版本漂移。

### 9.6 匹配 RPC 命名与字段

| 清单 v1.3 | 实际 proto | 判定 |
| --- | --- | --- |
| `EnqueueMatch` | `CreateMatchTicket` | **接受实际名**；票据模型与 Redis lease、超时恢复一致 |
| `CancelMatch` | `CancelMatchTicket` | **接受实际名**；明确取消的是票据 |
| `GetMatchStatus` | `GetMatchStatus` | **一致** |
| `ExtendMatch` | `ConfirmMatchFound` | 清单的 `Extend` 与“满员才开、确认/拒绝”行为不符；**以实际为准**，但建议改名 |

**改名建议**：`ConfirmMatchFound` → **`RespondMatchFound`**（请求/响应同步改名）。理由：请求含 `accepted=false`，是“接受或拒绝”，`Confirm` 只表达接受，易被 8003/客户端误用。该 proto 尚未合入 `main`、无存量调用，现在改成本最低；若已生成代码并被调用，则保留现名，在注释中写明 `accepted=false` 表示拒绝。

**必须补的字段**（不改名也要补）：

| 位置 | 现状 | 缺口 |
| --- | --- | --- |
| `CreateMatchTicketRequest` | `steam_id/tower_floor/party_size/power_score/selected_tags` | 缺 `tower_id`、`start_floor`、`mode`、`party_id`；无法校验塔门、发起者上界、赛季开放、好友队 |
| `MatchTicket` | `ticket_id/steam_id/tower_floor/party_size/power_score/tags/created_at/expires_at/status` | 同上；`party_size` 注释写“V2 固定 4”，与已定 1–4 自选、满员才开冲突，必须改注释 |
| `ConfirmMatchFoundResponse` | `run_id` | 可用；建议同时返回 `match_id` 便于对账 |

`status` 目前是 `uint32` + 注释枚举，建议改为 `enum MatchStatus`（0 排队/1 匹配/2 取消/3 过期/4 已确认），仅为可读性，不阻塞。

**Service 归属**：4 个匹配 RPC 实际放在 `service TowerClimbService` 内，但注释写“与 Run 同进程不同 service”。二者只能取其一：

- 推荐：同 proto 内新增 `service MatchmakingService`，同进程同端口，满足“不同 service”且不新增第 9 进程；
- 或者：保留同一 service，改注释与本清单表述，明确“同 service、不同模块”。

### 9.7 RPC 落地状态（对照 §2 的 17 个 P0）

> `item.proto` 头注释写“既有 16 个 RPC”，按 `service ItemService` 实际定义是 **15 个**（6 读 + 5 写 + 2 运维 + `ConsumeItems` + `UseItem`）；建议改注释，不改 service。

| 状态 | RPC | 说明 |
| --- | --- | --- |
| 已落地（12） | `GetInventory`、`GetItemInfo`、`GetItemInstance`、`GetLoadout`、`EquipItem`、`UnequipItem`、`GetLootSnapshot`、`CommitRunDrops`、`RollbackRunDrops`、`GrantByMail`、`GetItemLedger`、`ConsumeItems` | 主链完整；`GrantByMail` 只有发件 |
| **未落地（5）** | `GetMailbox`、`ClaimMail`、`RevokeMail`、`GetTowerGateStatus`、`UnlockTowerGate` | proto 无消息；迁移无 `item_mail`/`mail_attachment`/`tower_gate_unlock` |
| P1 已声明 | `UseItem` | 当前返回 `UNIMPLEMENTED` |
| 运维替代 | `AdminGrantItem`、`AdminRemoveItem` | 已取代 `AddItem`/`RemoveItem`，符合 §2.4 |

`ConsumeItems` 字段差异：

| 项 | 清单 | 实际 | 判定 |
| --- | --- | --- | --- |
| 请求条目 | `item_id`/`count`/`item_type` | `instance_id`/`item_id`/`count` | 实际更严格（按实例扣），但与聚合堆叠冲突，见 §9.3 |
| 上下文 | `context=BREAKTHROUGH/VARIANT_UNLOCK` | `reason` 字符串 | 可用，但需在文档固定 `reason` 枚举值，避免 8001/8002 各写各的 |
| 响应 | `consumed[]`/`inventory_version` | `result_sig`/`replayed` | 内部调用可接受；客户端不直连 |

### 9.8 建议改法与优先级

| 项 | 建议 | 类型 | 时机 |
| --- | --- | --- | --- |
| `ItemType` 5/6/7 | 不改 proto；清单补序号 | 文档 | 立即 |
| `ItemStack` 1–9 | 不改 proto；清单以实际编号为准 | 文档 | 立即 |
| `GetInventory` `stacks=6` | 不改 proto；补 4 条语义 | 文档 | 立即 |
| `ConfirmMatchFound` | 改名 `RespondMatchFound` | proto 改名 | 合并前 |
| 票据 4 字段 | 请求加 `tower_id/start_floor/mode/party_id`；票据镜像 | proto 加字段 | 合并前 |
| `party_size` 注释 | “1–4 自选、满员才开” | proto 注释 | 合并前 |
| 匹配 service | 拆 `MatchmakingService` 或改注释 | proto/文档 | 合并前 |
| 邮件 3 RPC + 塔门 2 RPC | 按 §2.3 补 proto + 迁移 | proto/schema | M11 前 |
| P-14 档位 | `LootEntry` 加 5 字段（方案 A） | proto 加字段 | DS 接入前 |
| 聚合堆叠 | 选 A 逐实例或 B `instance_ids` | proto/文档 | 材料页实现前 |
| 文档同步 | 联机增补 §2.3.1/§6.2、V2 §2.1/§4 的 `EnqueueMatch`/`CancelMatch`/`ExtendMatch` 改为实际名；`MatchTicket` 字段以实际 proto 为准并标注待补 4 字段 | 文档 | 与 proto 改名同批 |

---

## 10. 参考

- 《V2 服务边界文档》v1.5：D-V2-8004、D-V2-8006、D-MM-01、D-V2-8008-01、§2、§5。
- 《概要设计增补：4 人联机爬塔与赛季无限塔层》v1.10：§2.3.1、§3.4、§3.8.3、§3.8.7、§5.2、§5.7、§5.8、§6.2、§6.3、§6.5 M11–M15。
- 《概要设计增补：地图生成模块与工程质量体系接入》v1.7：§1.6、§3.4。
- 实际 proto：`origin/trae/agent-73464e69d090190b` 的 `Server/Common/proto/item.proto`、`tower_climb.proto`、`skill_system.proto`、`character_growth.proto`、`anti_cheat.proto`；迁移 `DataLayer/MySQL/migrations/001_item_service_v2.sql`、`002_v2_contract_increment.sql`。

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：V2 权威 RPC 与字段清单、与 5 RPC 骨架的差异、服务端下一步核对项 | 架构 |
| v1.1 | 2026-12-21 | 道具与经济收口：覆盖塔之石/碎片/消耗品/塔门碎片/邮件/流水；联机个人掉落快照；全绑定与塔门碎片唯一约束；邮件 30 天过期；明确外观归 8006。RPC 增至 16 个 P0；补 D-17–D-21、A-09–A-12。不改代码/proto/schema | 架构 |
| v1.2 | 2026-12-21 | 对齐 **P-14**：蓝整石 300bp、紫 120bp，金/红整石=0 且无整石掉落路径；`LootEntry`/新增 `TierRule` 字段；`WHOLE_STONE_PITY`/`SHARD_PITY` 分池；补 P0 校验项与 A-13。不改代码/proto/schema | 架构 |
| v1.3 | 2026-12-21 | 三处边界对齐：塔前匹配（8003）、举报/拉黑（8008+8003）、三类材料（8004）；P0 增至 17（`ConsumeItems`）；新增 §8 契约增量清单（无需变更/加字段/加 RPC/改表）与 C-1–C-7 冲突点；补 D-22–D-24、A-14–A-15。不改代码/proto/schema | 架构 |
| v1.4 | 2026-12-22 | **与实际 proto 对齐**（`origin/trae/agent-73464e69d090190b`）：`ItemType` 5/6/7、`ItemContainer` 0–3、`ItemStack` 1–9 均不用改；`GetInventory` `stacks=6` 认可并补 4 条语义；匹配 RPC 以实际命名为准，建议 `ConfirmMatchFound`→`RespondMatchFound` 并补 `tower_id/start_floor/mode/party_id`；确认邮件/塔门 5 个 P0 未落地、P-14 档位字段未入 `LootEntry`；新增 §9 实际 proto 对照表；§8 子节编号修正为 8.1–8.5 | 架构 |
