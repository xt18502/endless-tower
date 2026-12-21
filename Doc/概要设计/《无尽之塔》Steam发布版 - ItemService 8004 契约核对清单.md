# 《无尽之塔》Steam发布版 - ItemService 8004 契约核对清单

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.3 |
| 日期 | 2026-12-21 |
| 状态 | 核对清单（不改代码） |
| 基线 | 《V2 服务边界文档》v1.4（D-V2-8004 / D-V2-8006 / D-MM-01 / D-V2-8008-01）、联机增补 v1.9 §3.8/§5.2/§5.8/§6.2、`DataLayer/MySQL/schema.sql` |
| 当前骨架 | 8004 `ItemService` 已落地；`item.proto` 仅 5 个 RPC：`GetInventory`、`GetItemInfo`、`AddItem`、`RemoveItem`、`UseItem`；全部返回 `UNIMPLEMENTED` |
| 覆盖范围 | 塔之石、塔之石碎片、消耗品、塔门碎片、邮件与道具流水；**不含外观**（外观归 8006 `CosmeticService`，见 V2 文档 D-V2-8006） |

---

## 1. 结论

当前骨架**不是 V2 权威契约**：只有读接口的雏形，缺少掉落结算、装备、快照、审计与幂等；`AddItem`/`RemoveItem` 不能作为客户端或 8003 的公开写接口。

服务端下一步不是“把 5 个 RPC 填上实现”，而是：

1. 先把 `item.proto` 冻结为 V2 权威契约（补齐 RPC 与字段）；
2. 再把 `AddItem`/`RemoveItem` 降级为内部运维接口或删除；
3. 最后按“读接口 → 装备 → 快照 → 结算入库 → 审计/补偿”的顺序实现，全部用结构化错误码替代 `UNIMPLEMENTED`。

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

- [ ] 冻结 `item.proto`：补齐 §2.1/§2.3 的 16 个 P0 RPC 与 §3 消息；字段编号只增不改。
- [ ] 将 `AddItem`/`RemoveItem` 标记 deprecated 或移出公开 service；如需保留，改名 `AdminGrantItem`/`AdminRemoveItem` 并加 operator 鉴权。
- [ ] `GetInventory`：游标分页、`total`、`inventory_version`、过滤条件。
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
| A-01 | RPC 完整性 | §2.1/§2.3 的 16 个 P0 RPC 均可调用，返回结构化 `error_code`，无 `UNIMPLEMENTED` |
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

### 9.1 无需变更

| 项 | 说明 |
| --- | --- |
| 8 个业务进程与端口 | 匹配放 8003 进程内、举报放 8008，均不新增进程/端口 |
| 8003 Run/DS 分配/票据 | 匹配成功后复用现有 Run 编排与 `AllocationPort` |
| 8004 `GetInventory`/`UseItem`/`CommitRunDrops` | 语义不变；材料页用 `category`/`container` 过滤，不新开分页 RPC |
| P-14 掉率数值 | 属掉落表配置，随 `content_version` 冻结，不进 proto 常量 |
| 既有绑定/唯一约束 | 材料沿用 `bound=true`；塔门碎片唯一键不变 |

### 9.2 加字段 / 加枚举

| 契约 | 增量 | 兼容性 |
| --- | --- | --- |
| `item.proto` | `ItemType` 加 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL` | 枚举追加，旧值不变 |
| `item.proto` | `ItemStack` 加 `container`、`season_id`、`expires_at` | 加法 |
| `item.proto` | `GetInventoryRequest` 加 `category`、`container` | 加法；空值=旧行为 |
| `item.proto` | `LootEntry` 加 `floor_cap`（秘典每层 ≤1） | 加法 |
| `session.proto` | 新增消息 `MatchTicket`、`MatchFound`、`BlockEntry` | 新消息 |
| `anti_cheat.proto` | 新增消息 `ReportTicket`、`ReportEvidenceRef`、`MatchmakingRestriction` | 新消息 |
| `tower_climb.proto` | 结算/检查点不新增字段（材料走 8004） | 无变更 |

### 9.3 加 RPC

| 服务 | RPC | 级别 | 说明 |
| --- | --- | --- | --- |
| 8004 | `ConsumeItems` | **P0（第 17 个）** | 批量原子扣减；仅 8001/8002 内部调用 |
| 8003 | `EnqueueMatch`/`CancelMatch`/`GetMatchStatus`/`ExtendMatch` | P0 | 塔前匹配；DLC/无限塔返回 `MATCH_NOT_ALLOWED` |
| 8003 | `BlockPlayer`/`UnblockPlayer`/`GetBlocklist` | P0 | 拉黑；匹配/邀请生效 |
| 8008 | `SubmitReport`/`GetReportStatus`/`SubmitAppeal` | P0 | 举报受理、状态、7 天申诉 |
| 8001 | `Breakthrough` | P0（8001 侧） | 校验突破点与必成，调 8004 `ConsumeItems` |
| 8002 | `UnlockVariant` | P0（8002 侧） | 校验变体，调 8004 `ConsumeItems` |

### 9.4 改表（只增列/新增表，不改既有列语义）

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

### 9.5 与现有约束的冲突点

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

## 9. 参考

- 《V2 服务边界文档》v1.4：D-V2-8004、D-V2-8006、D-MM-01、D-V2-8008-01、§2、§5。
- 《概要设计增补：4 人联机爬塔与赛季无限塔层》v1.9：§2.3.1、§3.4、§3.8.3、§3.8.7、§5.2、§5.7、§5.8、§6.2、§6.3、§6.5 M11–M15。
- 《概要设计增补：地图生成模块与工程质量体系接入》v1.6：§1.6、§3.4。

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：V2 权威 RPC 与字段清单、与 5 RPC 骨架的差异、服务端下一步核对项 | 架构 |
| v1.1 | 2026-12-21 | 道具与经济收口：覆盖塔之石/碎片/消耗品/塔门碎片/邮件/流水；联机个人掉落快照；全绑定与塔门碎片唯一约束；邮件 30 天过期；明确外观归 8006。RPC 增至 16 个 P0；补 D-17–D-21、A-09–A-12。不改代码/proto/schema | 架构 |
| v1.2 | 2026-12-21 | 对齐 **P-14**：蓝整石 300bp、紫 120bp，金/红整石=0 且无整石掉落路径；`LootEntry`/新增 `TierRule` 字段；`WHOLE_STONE_PITY`/`SHARD_PITY` 分池；补 P0 校验项与 A-13。不改代码/proto/schema | 架构 |
| v1.3 | 2026-12-21 | 三处边界对齐：塔前匹配（8003）、举报/拉黑（8008+8003）、三类材料（8004）；P0 增至 17（`ConsumeItems`）；新增 §8 契约增量清单（无需变更/加字段/加 RPC/改表）与 C-1–C-7 冲突点；补 D-22–D-24、A-14–A-15。不改代码/proto/schema | 架构 |
