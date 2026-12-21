# 《无尽之塔》Steam发布版 - ItemService 8004 契约核对清单

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.0 |
| 日期 | 2026-12-21 |
| 状态 | 核对清单（不改代码） |
| 基线 | 《V2 服务边界文档》v1.1（D-V2-8004）、联机增补 v1.4 §5.2/§6.2、`DataLayer/MySQL/schema.sql` |
| 当前骨架 | 8004 `ItemService` 已落地；`item.proto` 仅 5 个 RPC：`GetInventory`、`GetItemInfo`、`AddItem`、`RemoveItem`、`UseItem`；全部返回 `UNIMPLEMENTED` |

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
| 10 | `GrantByMail` | 运营/8003 | `steam_id`、`items[]`、`reason`、`operator_id`、`idempotency_key` | `error_code`、`mail_id`、`granted_count` | 运营补发；必须审计 |
| 11 | `GetItemLedger` | 客户端/运营 | `steam_id`、`cursor`、`limit`、`change_types[]` | `error_code`、`entries[]`、`next_cursor` | 道具流水；客服/申诉 |

### 2.2 建议纳入（P1，首期可后置）

| # | RPC | 请求字段 | 响应字段 | 说明 |
| --- | --- | --- | --- | --- |
| 12 | `UseItem` | `steam_id`、`instance_id`、`count`、`context`（`run_id`/`floor_index`/`source`）、`idempotency_key` | `error_code`、`changes[]`、`inventory_version` | 消耗品使用；必须服务端校验，不允许客户端直接扣道具 |

### 2.3 非权威/应降级

| 当前 RPC | 处置 | 原因 |
| --- | --- | --- |
| `AddItem` | **删除或改名 `AdminGrantItem`**，仅运维内网 + operator 鉴权 | 直接加道具绕过快照/幂等/审计，不能作为 V2 公开写接口 |
| `RemoveItem` | **删除或改名 `AdminRemoveItem`**；正常消耗走 `UseItem`，回滚走 `RollbackRunDrops` | 直接删除无来源/无流水，易造成资损与无法审计 |

---

## 3. 权威消息与字段清单

### 3.1 通用类型

| 消息 | 字段 | 约束 |
| --- | --- | --- |
| `ItemStack` | `instance_id`、`item_id`、`count`、`quality`、`bound`、`source`、`run_id`、`drop_uid`、`state`、`created_at`、`updated_at` | `instance_id` 全局唯一；`(run_id, drop_uid)` 唯一；`state` 为枚举 |
| `ItemMeta` | `item_id`、`name_key`、`item_type`、`max_stack`、`tradable`、`bound_on_pickup`、`content_version` | 静态定义；不随玩家变化 |
| `ItemFilter` | `item_type`、`bound`、`source`、`state` | 全部可选；空=不过滤 |
| `PageRequest` | `offset`、`limit`、`cursor` | `limit` 上限建议 100；游标优先 |
| `EquippedSlot` | `slot`、`instance_id`、`item_id` | `slot` 为枚举；同一实例不能占多个槽 |
| `Loadout` | `slots[]`、`loadout_version` | 版本号用于乐观锁 |
| `LootEntry` | `item_id`、`min_count`、`max_count`、`weight`、`rarity`、`bound` | 来自不可变快照 |
| `FloorCheckpoint` | `floor_index`、`cleared_at`、`elapsed_ms`、`digest` | 与 8003 检查点一致 |
| `PickupEvent` | `drop_uid`、`floor_index`、`source_uid`、`item_id`、`owner_steam_id`、`picked_at` | 只接受已拾取事件 |
| `GrantedItem` | `instance_id`、`item_id`、`count`、`drop_uid` | 结算回执 |
| `LedgerEntry` | `ledger_id`、`change_type`、`instance_id`、`item_id`、`delta`、`ref`、`created_at` | 只追加，不修改 |
| `ItemContext` | `run_id`、`floor_index`、`source` | 使用/消耗上下文 |

### 3.2 关键字段约束

- `steam_id`：所有玩家数据 RPC 必填；服务端从会话/票据校验，不能只信请求体。
- `instance_id`：字符串（UUIDv7 或 16 字节 hex），全局唯一；不能用自增 int。
- `idempotency_key`：所有写 RPC 必填；作用域建议 `rpc_name + steam_id + key`，TTL ≥ 7 天。
- `run_id` / `run_seed`：`CommitRunDrops` 必填；`run_seed` 只用于复算 `drop_uid`，不落日志明文。
- `snapshot_sha`：64 位 hex；不匹配直接拒绝，不能“尽力而为”。
- `expected_loadout_version`：装备/卸下必填；不匹配返回版本冲突，不静默覆盖。
- `result_sig`：DS 结果签名；8004 只校验格式/存在性，签名验证由 8003/8008 完成。
- `error_code`：统一使用 `int32`；禁止用 `UNIMPLEMENTED` 作为业务错误。

### 3.3 建议错误码

在现有 `ErrorCode`（`SUCCESS/FAILED/INVALID_PARAMETER/DATABASE_ERROR/REDIS_ERROR/RPC_ERROR/UNAUTHORIZED/SERVICE_UNAVAILABLE/INVALID_REQUEST/RESOURCE_NOT_FOUND/INSUFFICIENT_PERMISSIONS`）之外，补充：

| 错误码 | 语义 | 触发场景 |
| --- | --- | --- |
| `IDEMPOTENCY_CONFLICT` | 同一幂等键不同请求体 | 重试参数不一致 |
| `SNAPSHOT_MISMATCH` | 快照哈希/版本不匹配 | 掉落表被替换或版本错 |
| `DROP_NOT_ELIGIBLE` | `drop_uid` 不在可能集合 | 伪造/异常掉落 |
| `DROP_ALREADY_GRANTED` | 同一 `drop_uid` 已入库 | 重复结算 |
| `INSUFFICIENT_ITEMS` | 数量不足 | 使用/删除超量 |
| `ITEM_BOUND` | 绑定道具不可交易/不可转移 | 装备/交易校验 |
| `INVENTORY_FULL` | 背包/堆叠上限 | 入库失败 |
| `LOADOUT_VERSION_CONFLICT` | 装备版本冲突 | 并发改装备 |
| `RUN_NOT_SETTLED` | Run 未到可结算状态 | 提前提交 |
| `CALLER_NOT_ALLOWED` | 调用方无权限 | 客户端直连写接口 |

---

## 4. 与当前骨架的差异

| # | 当前骨架 | V2 权威要求 | 差异/风险 | 处置 |
| --- | --- | --- | --- | --- |
| D-01 | 5 个 RPC | 至少 11 个 P0 RPC + 1 个 P1 | 缺 7 个关键 RPC（实例/装备/快照/结算/回滚/补发/流水） | 按 §2.1 补齐 |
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
| D-15 | 无 item 表/事务 | `item_instance`/`item_ledger`/`item_drop_snapshot` | 数据无处落地 | 新增表方案单独评审；本文不改 schema |
| D-16 | 无测试/指标 | 契约、幂等、并发、故障注入 | 上线即资损风险 | 按 §5 验收 |

---

## 5. 服务端下一步核对清单

### P0：契约冻结与读路径

- [ ] 冻结 `item.proto`：补齐 §2.1 的 11 个 RPC 与 §3 消息；字段编号只增不改。
- [ ] 将 `AddItem`/`RemoveItem` 标记 deprecated 或移出公开 service；如需保留，改名 `AdminGrantItem`/`AdminRemoveItem` 并加 operator 鉴权。
- [ ] `GetInventory`：游标分页、`total`、`inventory_version`、过滤条件。
- [ ] `GetItemInfo`：只返回静态 `ItemMeta`；按 `content_version` 加载配置。
- [ ] `GetItemInstance`：校验 `steam_id` 归属；不存在返回 `RESOURCE_NOT_FOUND`。
- [ ] `GetLoadout`：返回槽位、实例、`loadout_version`；空槽明确表示。
- [ ] 统一错误码：删除 `UNIMPLEMENTED` 业务返回；补 §3.3 错误码映射。
- [ ] 调用方鉴权：8004 只接受 8003（mTLS/服务 token）与网关受控读；客户端直连写返回 `CALLER_NOT_ALLOWED`。

### P0：装备与快照

- [ ] `EquipItem`/`UnequipItem`：槽位枚举、绑定/职业限制、`expected_loadout_version` 乐观锁、幂等键。
- [ ] `GetLootSnapshot`：按 `snapshot_sha` 或 `season_id+tower_id+content_version` 查询；校验 sha256；DS 只读。
- [ ] 快照不可变：发布后禁止原地修改；变更必须升 `version`/`content_version`。

### P0：结算入库

- [ ] `CommitRunDrops` 请求字段完整：`run_id`、`run_seed`、`snapshot_sha`、`checkpoints`、`pickup_events`、`result_sig`、`idempotency_key`。
- [ ] `drop_uid` 复算：`H(run_seed, floor_index, source_uid, roll_index)` 与 DS 一致；不一致返回 `DROP_NOT_ELIGIBLE`。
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
| A-01 | RPC 完整性 | §2.1 的 11 个 P0 RPC 均可调用，返回结构化 `error_code`，无 `UNIMPLEMENTED` |
| A-02 | 结算幂等 | 同一 `run_id` + `idempotency_key` 重复 10 次，`item_instance`/`item_ledger` 不重复增长 |
| A-03 | 快照校验 | `snapshot_sha` 不匹配时返回 `SNAPSHOT_MISMATCH`，不写任何道具 |
| A-04 | 掉落防伪 | 伪造 `drop_uid` 返回 `DROP_NOT_ELIGIBLE`；重复 `drop_uid` 返回 `DROP_ALREADY_GRANTED` |
| A-05 | 装备并发 | 两个客户端同时装备，只有一个成功，另一个返回 `LOADOUT_VERSION_CONFLICT` |
| A-06 | 权限 | 客户端直连 8004 写接口返回 `CALLER_NOT_ALLOWED`；8003 调用成功 |
| A-07 | 审计 | 每笔道具变化都能在 `item_ledger` 找到对应流水，且可按 `run_id` 追溯 |
| A-08 | 兼容 | 旧 `SkillResonanceService` 流量在兼容窗口内由 8002/网关承接，不落到 8004 |

---

## 7. 明确不做

- 本文不修改 `item.proto`、不修改 `schema.sql`、不修改 8004 代码；
- 不在本文定义具体 DDL、索引与迁移脚本；
- 不在本文展开 UI 背包/装备交互；
- 不改变 8004 端口与 D-V2-8004 决策。

---

## 8. 参考

- 《V2 服务边界文档》v1.1：D-V2-8004、§2、§5。
- 《概要设计增补：4 人联机爬塔与赛季无限塔层》v1.4：§5.2、§6.2、§6.3、M3。
- 《概要设计增补：地图生成模块与工程质量体系接入》v1.4：§1.6、§3.4。
