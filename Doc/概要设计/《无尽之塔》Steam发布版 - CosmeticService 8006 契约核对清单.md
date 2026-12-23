# 《无尽之塔》Steam发布版 - CosmeticService 8006 契约核对清单

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.2 |
| 日期 | 2026-12-23 |
| 状态 | 契约已实现（`e7a49bd`）；C-1–C-4 已修复（`4196739`）；**§8-3 补发任务已实现（2026-12-23），缺口关闭** |
| 文档类型 | 契约核对清单（实现口径固化 / 调用方限制 / 幂等 / 错误码 / 验收） |
| 基线 | 《V2 服务边界文档》v1.7（D-V2-8006）、联机增补 v1.13 §3.8/§5.7/§6.2、`DataLayer/MySQL/migrations/008_cosmetic_service.sql`、`Server/Config/service_config.json` |
| 实际实现 | `Server/Services/Cosmetic/`（`CosmeticServiceImpl`、`CosmeticCatalog`、`CosmeticCallGuard`、`SteamInventoryGateway`、`MySqlCosmeticRepository`、`InMemoryCosmeticRepository`），28 个单测 |
| 覆盖范围 | `cosmetic.proto` 7 个 RPC 的实现语义、目录加载、幂等键、表职责、错误码、调用方矩阵、目录数据空缺 |
| 不在范围 | Steamworks SDK 真实接入（当前为 `UnavailableSteamInventoryGateway`）、运营后台 UI、外观内容制作 |

---

## 1. 结论

1. 8006 已从骨架变为真实现：`GetCosmeticCatalog`/`GetCosmeticInventory`/`GrantCosmetic`/`RevokeCosmetic`/`SyncInventory`/`ReconcileMarket`/`ApplyRefund` 七接口全部落地，旧的 `Services/Trading/` 保留源码但不构建、不注册。
2. proto 只给了字段与注释，未定“边界语义”。实现先按最小口径定了 13 条，本文逐条固化（§3，编号 **S-01–S-13**），并追加 6 条从实现读出的补充口径（**S-14–S-19**）避免下一轮再猜。
3. 四处建议修正已全部修复（`4196739`，落法规格见 §11）：
   - **C-1 已修** 退款单号唯一：迁移 `009` 加 `uk_cosmetic_refund_ticket (steam_id, external_ref)`，`ApplyRefund` 先按单号查重，命中即 `replayed=true`，换 `idempotency_key` 也不会再撤第二笔。
   - **C-2 已修** 退款与撤销统一走 `RemoveSteamItemFor`：先 Steam `RemoveItem`，失败 `-7` 且不落状态。
   - **C-3 已修** `internal_token` 为空时 fail closed：写 RPC 一律 `CALLER_NOT_ALLOWED`，只读 RPC 不受影响。
   - **C-4 已修** 8006 `dependencies` 改为 `["MySQL"]`。
4. 权限拒绝不走 `error_code`，走 gRPC `PERMISSION_DENIED` + message `CALLER_NOT_ALLOWED`（与 8004 同风格，与 8008 管理面的 `error_code=-38/-10` 不同）。两种风格并存已在 §6 登记，本轮不改。
5. `Config/cosmetic_catalog.json` 仓库内不存在，目录数据尚未落地：目录为空时 `GetCosmeticCatalog` 返回 200 + 空 `entries`，`GrantCosmetic` 对所有 `cosmetic_id` 返回 `-9`。这是当前最大的功能空缺（§8）。
6. 8006 依赖已收敛为只 `MySQL`（`service_config.json`，C-4 已修），实现与声明一致；Redis 零引用。
7. **§8-3 已闭环（2026-12-23）**：`steam_item_id=0` 的待回填发放由 `CosmeticService --backfill-steam-items` + 迁移 `012` 补发，4 个用例含“补发后退款能撤物”；剩余空缺只有 8-1（目录文件）与 8-2（SDK 接入）。

---

## 2. RPC 清单与权威度

| # | RPC | 鉴权 | 权威/职责 | 实现状态 |
| --- | --- | --- | --- | --- |
| 1 | `GetCosmeticCatalog` | 无 | 读 `Config/cosmetic_catalog.json` 的静态目录（不入库） | 已实现 |
| 2 | `GetCosmeticInventory` | 无 | 读 `cosmetic_inventory` 本地镜像（非 Steam 权威） | 已实现 |
| 3 | `GrantCosmetic` | 写鉴权 | 发放外观；`cosmetic_grant` 幂等 + `cosmetic_inventory` 落账 | 已实现 |
| 4 | `RevokeCosmetic` | 写鉴权 | 撤销单笔发放（可联动 Steam 撤物） | 已实现 |
| 5 | `SyncInventory` | 写鉴权 | 按 Steam 快照对齐本地镜像（单人 / 批量） | 已实现（Steam 未接入时 `-7`） |
| 6 | `ReconcileMarket` | 写鉴权 | 记录市场归属变化，**不改归属** | 已实现（Steam 未接入时 `-7`） |
| 7 | `ApplyRefund` | 写鉴权 | 退款：撤销最近一笔 OWNED | 已实现 |

- “写鉴权”= `x-endless-caller` ∈ `{TowerClimbService, SteamService, AdminTool}` 且 `x-endless-token` 与进程内部 token 一致（S-11）。
- 两个只读 RPC 不鉴权，但也不写任何数据；客户端可经网关直调只读，不可直调 5 个写 RPC。

---

## 3. 实现先定的语义（逐条固化）

> 每条给：现状口径 → 实现位置 → 判断。**【保留】**= 按现状写进契约；**【已修 C-x】**= 原建议已按 §11 落地，本节写的是修复后的口径。

### S-01 `GetCosmeticCatalog.content_version` 只认 0 或当前版本 【保留】

- `content_version=0` → 返回当前目录全量；显式传当前版本号 → 同样返回全量；
- 其他任何值 → `error_code=-2`（`INVALID_PARAMETER`），且响应仍带 `content_version=current`，方便客户端自愈；
- **不做历史版本回退**，不缓存历史目录。
- 实现：`CosmeticServiceImpl::GetCosmeticCatalog`（`CosmeticServiceImpl.cpp` 94–132）。
- 理由：外观目录只影响展示，历史版本回退会引入“同一 cosmetic_id 多版本 itemdefid”的映射歧义，收益不足。

### S-02 目录 JSON 结构与容错 【保留】

- 根结构：`{"content_version": <uint>, "cosmetics": [ {...} ]}`；
- 条目 `content_version` **统一取根值**，条目内即使写了也忽略；
- 缺字段用默认值（`itemdefid=0`、`name_key/set_id=""`、`rarity=0`、`tradable=false`、`marketable=false`）；
- 非法条目**跳过并告警**：非对象、缺 `cosmetic_id`、`cosmetic_id` 为空或超 64 字符；
- 文件缺失/JSON 解析失败 → **空目录**（不报错、不阻塞启动），`content_version=0`。
- 实现：`CosmeticCatalog::LoadFromFile`（`CosmeticCatalog.cpp` 69–152）。

### S-03 发放幂等只按 `idempotency_key` 【保留，附注】

- 判重键：`cosmetic_grant.idempotency_key`（主键，**全局唯一**，不区分 player/服务）；
- 同 key + 同请求体（`steam_id`、`cosmetic_id`、`run_id`、`drop_uid` 全等）→ 返回首次结果，`replayed=true`，不重复发放；
- 同 key + 任一分量不同 → `-43`（`IDEMPOTENCY_CONFLICT`）；**换 `run_id`/`drop_uid` 同样 `-43`**；
- `run_id`/`drop_uid` 不参与 `grant_id` 派生，只落 `cosmetic_grant` 做审计。
- 附注（风险）：key 是全局命名空间，两个调用方撞同一串 key 会被判 `-43`；建议调用方按 `服务名:业务id` 前缀生成（如 `8003:runid:dropid`）。
- 实现：`GrantCosmetic`（165–290）、`MySqlCosmeticRepository::FindAction`。

### S-04 `grant_id` 生成规则 【保留】

- `grant_id = "cg" + SHA256("<steam_id>|<cosmetic_id>|<idempotency_key>")` 的**前 32 个 hex 字符**（取 digest 前 16 字节），总长 34；
- 同一幂等键必然同一 `grant_id`，可离线复算校验；
- 同步入库（Steam 快照新增）的行用前缀 `cs`：`"cs" + SHA256("<steam_id>|<steam_item_id>")` 前 32 hex，与发放行不冲突。
- 实现：`MakeGrantId`（36–50）、`CosmeticServiceImpl::SyncPlayer`（426–428）。

### S-05 未接 Steam SDK 时 Grant 仍本地落账 【保留，附缺口】

- `steam_gateway_->Available()==false`（当前默认）或 Steam 加物失败 → 不报错，落 `cosmetic_inventory(state=OWNED)`，`steam_item_id=0` 表示**待回填**；
- 响应 `error_code=0`、`state=OWNED`、`steam_item_id=0`；
- **补发已闭环（2026-12-23）**：`steam_item_id=0` 的行仍被 `SyncInventory` 跳过（S-08，避免误判丢失），但新增 `CosmeticService --backfill-steam-items` 补偿任务按 `cosmetic_grant` 中 `steam_item_id=0 && action=grant` 逐笔回填，作为对账前置步骤；含“补发后退款能撤物”用例（§8-3、A-18）。
- 实现：`GrantCosmetic`（221–235、250–257）。

### S-06 撤销的幂等与未命中 【保留】

- 已撤销的同一 `grant_id` 再撤销（**换 key**）→ `error_code=0`、`revoked=true`、`replayed=true`，**不重复写审计**；
- 同 key 重放 → `replayed=true`（key 命中即返回，不再查库状态）；
- 未知 `grant_id` 或属于他人 → `-9`（`RESOURCE_NOT_FOUND`），不区分“不存在”与“不是你的”，避免探测；
- Steam 撤物失败 → `-7`，**状态保持 OWNED**（不回滚本地，不静默成功）。
- 实现：`RevokeCosmetic`（292–400）。

### S-07 `ApplyRefund` 的定位与幂等 【已修 C-1/C-2】

- proto 无 `grant_id`，退款按该玩家**最近一笔 OWNED** 执行：`ORDER BY acquired_at DESC, grant_id DESC LIMIT 1`；
- 无 OWNED → `-9`；
- 撤销结果：`state=REVOKED`、`reason="refund"`、响应 `grant_id` 为被撤的那笔；
- **幂等（C-1 已修）**：先按 `idempotency_key` 查 `cosmetic_grant`；再按 `(steam_id, external_ref)` 走 `FindRefund` —— **换 key、同一退款单号也返回首次结果**（`replayed=true`，`grant_id`/`state` 取首次）。DB 侧由迁移 `009` 的 `uk_cosmetic_refund_ticket (steam_id, external_ref)` 兜底并发，`ApplyStateChange` 冲突时读回首次结果，**绝不撤第二笔**；同 key 不同请求体 → `-43`。
- **撤物（C-2 已修）**：与 `RevokeCosmetic` 统一走 `RemoveSteamItemFor`——先 Steam `RemoveItem`，失败 `-7` 且**不落状态**（仍是 OWNED）；`steam_item_id=0` 视为 Steam 侧尚无物品，仅改本地镜像并告警。
- 实现：`ApplyRefund`、`RemoveSteamItemFor`、`FindRefund`、`LatestOwned`；迁移 `009_cosmetic_refund_ticket.sql`。

### S-08 `SyncInventory` 单人/批量口径 【保留】

- `steam_id!=0`：同步该玩家；`steam_id==0`：批量模式，`ListTrackedSteamIds(batch_size)` **只枚举本地已有库存的玩家**，不遍历全服；
- `batch_size` 默认 **100**、上限 **500**（0 或超限按默认/上限收敛）；**单轮无游标**，批量语义是“每次取前 N 个已跟踪玩家”，多轮由调度器重复调用；
- 快照中 `steam_item_id=0` 或 `cosmetic_id` 为空的条目跳过；
- 本地 `steam_item_id=0` 的 OWNED 行**不动**（不能据此判定 Steam 侧丢失）；本地有、快照无 → 置 `REVOKED`；
- `drifted_count = added_count + removed_count`（是**条数**，不是去重后的物品数）；
- 批量中任一玩家失败 → 整体返回 `-7`，已处理玩家**不回滚**（非事务）。
- 实现：`SyncInventory`/`SyncPlayer`/`SyncBatch`（402–520）。

### S-09 `ReconcileMarket` 只记账不改归属 【保留】

- 只写 `market_reconciliation`，**不改** `cosmetic_inventory` 的归属/状态；
- `changed_count` 只计**新记录**（`INSERT IGNORE` 生效行），按主键 `(steam_id, steam_item_id, changed_at)` 去重；
- 响应 `changes[]` 只回本次新插入的记录；`steam_item_id=0` 的变更跳过；
- 参数校验：`steam_id=0`、`window_start=0`、`window_end<=window_start` → `-2`。
- 实现：`ReconcileMarket`（522–588）、`RecordMarketChange`（529–547）。

### S-10 Steam 端口未配置时对账类 RPC 返回 `-7` 【保留】

- `SyncInventory`、`ReconcileMarket` 在 gateway `Available()==false` 时直接 `-7`（`SERVICE_UNAVAILABLE`），**不返回 0 差异**、不落任何行；
- 语义：没有快照就不可能算出真实差异，返回 0 会让调用方误以为“已对齐”。
- `RevokeCosmetic`/`ApplyRefund` 撤物失败同样 `-7`（统一走 `RemoveSteamItemFor`），且都不落状态；`steam_item_id==0` 时不需要 Steam，只改本地镜像。
- 实现：`SyncInventory` 498–504、`ReconcileMarket` 544–549、`RevokeCosmetic` 351–362。

### S-11 调用方限制（5 写 / 2 读） 【已修 C-3】

- 写 RPC 要求 metadata：`x-endless-caller` ∈ `{TowerClimbService, SteamService, AdminTool}`，且 `x-endless-token` 等于进程内部 token（`ServiceRunner::InternalToken()`）；
- 两个只读 RPC **不鉴权**；
- 失败统一返回 gRPC `PERMISSION_DENIED`，message 固定 `CALLER_NOT_ALLOWED`，**不写 `error_code`**；
- **fail closed（C-3 已修）**：`internal_token` 为空时，写 RPC **一律拒绝**（`CALLER_NOT_ALLOWED`），不再“只校验调用方名字”；启动时打 error 日志提示未配置 token；只读 RPC 不受影响。
- 实现：`CosmeticCallGuard::IsAllowedCall`，metadata 常量 `x-endless-caller` / `x-endless-token`。

### S-12 目录不入库，只建 3 张表 【保留】

- 建表：`DataLayer/MySQL/migrations/008_cosmetic_service.sql`（可重复执行）——`cosmetic_inventory`、`cosmetic_grant`、`market_reconciliation`；
- 目录来自 `Config/cosmetic_catalog.json`（或 `ENDLESS_TOWER_COSMETIC_CATALOG` 环境变量/显式路径），**不落库**；仓库**不附带**目录文件；
- 外观**不写** `item_instance`（道具归 8004），8006 与 8004 无数据交叉。
- 注：`schema.sql` 未合并这 3 张表，走 migration 增量，符合“不改共享 schema”的约定。

### S-13 依赖声明 【已修 C-4】

- `service_config.json` 的 8006 `dependencies` 现为 `["MySQL"]`；
- 实现只连 MySQL（`CosmeticCore` 只链 `Common`/`Proto`，`Cosmetic/` 下 Redis 零引用，无缓存、无分布式锁），声明与实际一致；
- 若后续要给 `GetCosmeticInventory` 加缓存，需同时补 Redis 实现、`dependencies` 与本节登记。

### S-14 库存查询口径 【补充】

- `steam_id=0` → `-2`；`limit` 默认 **100**、上限 **200**；`offset` 直接透传；
- `total` = 该玩家满足条件的总行数（不受 limit 影响）；`last_synced_at` 取镜像里最近一次同步时间（0 = 从未同步）；
- 分页无稳定排序承诺（当前按仓储实现顺序），客户端不应假设顺序。
- 实现：`GetCosmeticInventory`（134–163）。

### S-15 字段长度约束 【补充】

| 字段 | 上限（超出 → `-2`） |
| --- | --- |
| `cosmetic_id` | 64 |
| `idempotency_key` | 96 |
| `run_id` | 64 |
| `drop_uid` | 96 |
| `reason` | 255 |
| `external_ref` | 128 |

### S-16 失败码与“已达成”的区分 【补充】

- 目标状态已达成（重复撤销）→ **成功 + `replayed=true`**，不报冲突；
- 参数非法 → `-2`；记录不存在 → `-9`；依赖不可用 → `-7`；落库失败 → `-3`（`DATABASE_ERROR`）；幂等键冲突 → `-43`；
- 竞态下同一 key 并发发放：落库失败后读回首次结果返回 `replayed=true`，仍不重复发放。
- 实现：`GrantCosmetic` 259–278、`RevokeCosmetic` 376–392。

### S-17 重新发放 【补充】

- 同一玩家同一 `cosmetic_id` 换新 `idempotency_key` → 新建一行 OWNED（`grant_id` 不同），**不合并、不判重**；外观允许多份（可送人/市场），这与“不做玩家交易”不冲突。
- 单测：`RegrantAfterRevokeCreatesNewOwnedRow`。

### S-18 无 DB 降级 【补充】

- `CreateCosmeticRepository()` 在数据库不可用时降级为 `InMemoryCosmeticRepository`（进程内），仅用于本地/单测；降级时重启即丢数据，清单要求：生产环境必须 MySQL，内存仓储**不得**用于联调以外的环境。

### S-19 审计口径 【补充】

- `cosmetic_grant` 是“写动作审计 + 幂等表”：每次 grant/revoke/refund **一行**，含 `reason`、`external_ref`、`run_id`、`drop_uid`、`created_at`；
- 只有**真正发生写入**的动作才落行；重放（key 命中）不写新行 → 审计条数 = 真实动作数；
- 幂等表不清理（当前无 TTL）；如需归档，按 `created_at` 冷备，不删主键。

---

## 4. 调用方矩阵

| 调用方 | 只读 2 个 | 写 5 个 | 说明 |
| --- | --- | --- | --- |
| 客户端（经网关） | 允许 | **禁止** | 只读不鉴权；写被 `PERMISSION_DENIED` 拒绝 |
| 8003 TowerClimb | 不调（自己读快照） | 允许：`GrantCosmetic`（掉落/首通发放） | caller 必须填 `TowerClimbService` |
| 8007 Steam | 允许 | 允许：`GrantCosmetic`（DLC/购买发货）、`ApplyRefund`（退款回调） | caller `SteamService` |
| 运营后台 | 允许 | 允许：`RevokeCosmetic`（误发回收）、`SyncInventory`/`ReconcileMarket`（补跑） | caller `AdminTool`；无专用管理 RPC，沿用同一 token |
| 8004 Item | **不调** | **不调** | 道具/外观数据隔离；8004 不写 `cosmetic_*`，8006 不写 `item_instance` |
| 8005 Season | 不调 | 不调 | 榜单不依赖外观 |
| 8008 AntiCheat | 不调 | 不调 | 处罚不影响外观归属；违规外观回收走 `AdminTool` + `RevokeCosmetic` |
| 定时任务（对账） | — | 允许：`SyncInventory(steam_id=0)`、`ReconcileMarket` | 建议以 `AdminTool` 身份 + 独立 token |

**边界结论**：8006 的写入口只有 3 个身份；`SteamService` 是唯一处理“Steam 侧经济事件”的调用方；运营只借 `AdminTool` 身份，不另开管理面（与 8008 的独立管理面不同，因为这里没有处罚类高危操作）。

---

## 5. 表职责

### 5.1 三张表

| 表 | 职责 | 主键/唯一 | 谁写 | 说明 |
| --- | --- | --- | --- | --- |
| `cosmetic_inventory` | 玩家外观**本地镜像**（每笔发放一行） | PK `(steam_id, grant_id)` | 8006 | `state` 1=OWNED 2=REVOKED；`steam_item_id=0` 表示待回填；`last_synced_at` 由 Sync 刷新 |
| `cosmetic_grant` | 写动作**审计 + 幂等** | PK `idempotency_key`；**UNIQUE `uk_cosmetic_refund_ticket (steam_id, external_ref)`**（迁移 009） | 8006 | `action ∈ {grant, revoke, refund}`；含 `run_id`/`drop_uid`/`reason`/`external_ref`；重放不写新行；**非退款动作 `external_ref` 为 `NULL`**（NULL 不参与唯一键判重），退款动作为单号字符串 |
| `market_reconciliation` | 市场归属变化**流水** | PK `(steam_id, steam_item_id, changed_at)` | 8006 | 只记变化后的 `owner_steam_id` 与窗口，不记买卖双方、不定价、不改归属 |

### 5.2 非表资产

| 资产 | 位置 | 是否入库 | 说明 |
| --- | --- | --- | --- |
| 外观目录 | `Config/cosmetic_catalog.json` | **否** | 只读加载；**仓库当前无此文件**（§8） |
| 外观定义权威 | Steamworks itemdef | 否 | `tradable`/`marketable` 由 itemdef 决定，游戏侧只读 |

### 5.3 依赖

| 项 | 声明 | 实际 | 处置 |
| --- | --- | --- | --- |
| MySQL | 有 | 有（`DatabasePool`） | 保留 |
| Redis | **无**（C-4 已改为只声明 MySQL） | 无引用 | 已收敛；加缓存时再补声明与实现 |
| Steamworks SDK | 契约要求 | 未接入（`UnavailableSteamInventoryGateway`） | 对账类 RPC 返回 `-7`，发放/撤销本地可用 |

---

## 6. 错误码

在 `error_code` 通道返回（gRPC status 均为 `OK`）：

| 码 | 名称 | 8006 触发场景 |
| --- | --- | --- |
| 0 | `SUCCESS` | 正常；`replayed=true` 也走 0 |
| -2 | `INVALID_PARAMETER` | 目录版本非 0/当前；`steam_id=0`；字段超长；退款窗口非法 |
| -3 | `DATABASE_ERROR` | 发放/撤销/退款落库失败 |
| -7 | `SERVICE_UNAVAILABLE` | Steam gateway 未配置（`SyncInventory`/`ReconcileMarket`）；**撤销/退款 `RemoveItem` 失败**（不落状态）；仓储未就绪；目录为空指针 |
| -9 | `RESOURCE_NOT_FOUND` | 未知 `cosmetic_id`；未知/他人 `grant_id`；退款时无 OWNED |
| -43 | `IDEMPOTENCY_CONFLICT` | 同 `idempotency_key` 不同请求体（发放/撤销/退款） |

**权限拒绝（第 7 类）**：gRPC `PERMISSION_DENIED` + message `CALLER_NOT_ALLOWED`，**不带 `error_code`**，与 8004 的 `ItemCallGuard` 完全同风格。与 8008 管理面（`error_code=-38/-39`）不一致，两者并存原因：8008 管理面要区分 token 失效与 IP 不白名单；8006 只有一个“调用方不在白名单”的原因。**结论：本轮维持现状**；若未来统一，建议统一到 gRPC status（可带 `ErrorInfo` detail），而不是把鉴权失败塞进业务码。

---

## 7. 幂等与并发

| 场景 | 行为 |
| --- | --- |
| 同 key 同请求体（发放） | 返回首次 `grant_id`/`steam_item_id`/`state`，`replayed=true` |
| 同 key 不同请求体（含换 `run_id`/`drop_uid`） | `-43`，不落任何写 |
| 并发同 key 发放 | 一方落库成功，另一方读回首次结果，`replayed=true`，不重复发放 |
| 同 key 撤销已撤销项 | `replayed=true`，`revoked=true`，不重复审计 |
| 换 key 撤销已撤销项 | 同上（状态已达成不报错） |
| 同 key 退款 | `replayed=true`，返回原 `grant_id` |
| **同 `external_ref` 换 key 退款** | **`replayed=true`，返回首次 `grant_id`/`state`，不再撤第二笔**（C-1 已修：`FindRefund` + `uk_cosmetic_refund_ticket`；并发冲突时读回首次结果） |
| 撤销/退款与 Steam 撤物 | 先 `RemoveItem`：失败 → `-7` 且本地保持 OWNED（撤销/退款一致，C-2 已修）；`steam_item_id=0` 时跳过 Steam、只改本地 |

---

## 8. 目录数据与 Steam 接入的空缺

| # | 空缺 | 当前表现 | 影响 | 建议 |
| --- | --- | --- | --- | --- |
| 8-1 | `Config/cosmetic_catalog.json` 不存在 | 目录空、`content_version=0`；`GetCosmeticCatalog` 返回 200+空列表；`GrantCosmetic` 对任意 `cosmetic_id` 返回 `-9` | 外观发放全链路不可用；客户端拿到空目录 | 由内容侧提供目录文件（含 `content_version`），随内容包发版；仓库可不附带，但**部署包必须带** |
| 8-2 | Steamworks SDK 未接入 | `SyncInventory`/`ReconcileMarket` 恒 `-7`；发放 `steam_item_id=0` | 外观只在游戏库内“记账”，Steam Inventory 无物品 | M-V2-07 接 SDK 后补 `Available()` 与真实 `AddItem/RemoveItem/GetAllItems/GetMarketChanges` |
| 8-3 | ~~`steam_item_id=0` 无补发路径~~ **已闭环（2026-12-23）** | 原：Sync 跳过这些行、早期发放不回填 | 已实现补偿任务，不再长期停留待回填 | `CosmeticService --backfill-steam-items`（启动参数）+ 迁移 `012` + 4 个用例（含“补发后退款能撤物”）；扫 `cosmetic_grant` 中 `steam_item_id=0 && action=grant` 逐笔回填，作为对账前置步骤 |
| 8-4 | 目录无版本历史 | 非当前版本请求 `-2` | 老客户端跨版本可能全部拿不到目录 | 客户端按“拿不到就本地兜底缓存”处理；内容侧变更目录时同步升 `content_version` |

> **8-3 闭环说明**：原风险为“`steam_item_id=0` 只有写入、没有回收”→ 接 SDK 后早期发放永不回填、退款也撤不到物。现已由 `--backfill-steam-items` 关闭：回填后 `steam_item_id` 非 0，退款/撤销走 `RemoveSteamItemFor` 可正常撤物（新增用例覆盖）。仍建议把补发作为 `SyncInventory` 前置步骤定期跑，以覆盖补偿任务上线前的历史数据。

---

## 9. 验收项

| # | 验收项 | 判据 | 现有单测 |
| --- | --- | --- | --- |
| A-01 | 目录只认当前版本 | 传 0/当前 → 200；传其他 → `-2` 且回带当前版本 | `CatalogRejectsUnknownContentVersion` |
| A-02 | 目录容错 | 文件缺失 → 空目录 200；条目缺 `cosmetic_id`/超长 → 跳过且不缺条目序号 | `MissingFileServesEmptyCatalog`、`CatalogServesConfiguredEntries` |
| A-03 | 发放幂等 | 同 key 重放 `replayed=true` 且库存不增行；换字段 `-43` | `GrantCreatesOwnedInventoryAndReplays`、`GrantRejectsConflictingIdempotencyKey` |
| A-04 | `grant_id` 可复算 | `cg`+32hex 与手工 SHA256 一致 | 由 A-03 覆盖 |
| A-05 | 无 Steam 仍落账 | `steam_item_id=0` + 200；Steam 可用时回填非 0 | `GrantBackfillsSteamItemIdWhenGatewayAvailable` |
| A-06 | 撤销幂等与未命中 | 换 key 重复撤 → `revoked=true,replayed=true` 且审计不加行；未知/他人 → `-9` | `RevokeMarksRevokedAndReplays`、`RevokeRejectsUnknownGrant`、`RevokeRejectsOtherPlayersGrant` |
| A-07 | 退款定位 | 撤最近一笔 OWNED（`acquired_at` desc, `grant_id` desc）；无 OWNED → `-9` | `ApplyRefundRevokesLatestOwnedAndReplays`、`ApplyRefundWithoutOwnedGrantIsRejected` |
| A-08 | 批量同步边界 | 只枚举本地已有玩家；`batch_size` 默认 100/上限 500；`steam_item_id=0` 行不动；`drifted=added+removed` | `SyncInventoryAddsAndRemovesDrift` |
| A-09 | 市场对账去重 | 同 `(steam_id, steam_item_id, changed_at)` 只记一次，`changed_count` 只计新行，不改库存 | `ReconcileMarketRecordsChangesOnce` |
| A-10 | 未接 Steam 不伪造 | 两个对账 RPC → `-7` | `SyncInventoryRequiresSteamGateway`、`ReconcileMarketRequiresSteamGateway` |
| A-11 | 写鉴权 | 客户端直调、非白名单 caller、错 token 全被 `PERMISSION_DENIED`；只读两接口无鉴权可调 | `GrantRejectsClientDirectCall`、`GrantRejectsNonWhitelistedCaller`、`GrantRejectsWrongInternalToken` |
| A-12 | 撤销失败保状态 | Steam 撤物失败 → `-7` 且仍 OWNED | `RevokeKeepsOwnedWhenSteamRemoveFails` |
| A-13 | 退款外部引用冲突 | 同 key 不同 `external_ref` → `-43` | `ApplyRefundRejectsConflictingExternalRef` |
| A-14 | 重新发放 | 换 key 再发 → 新行 OWNED | `RegrantAfterRevokeCreatesNewOwnedRow` |
| A-15 | 不写道具表 | `Server/` 全量检索：8006 不出现 `item_instance` 写操作 | 代码评审 |
| A-16 | C-1/C-2 回归（已修复） | 同 `external_ref` 换 key → `replayed=true` 且只撤一笔；退款撤物失败 → `-7` 且仍 OWNED | `ApplyRefundIsIdempotentPerExternalRef`、`ApplyRefundKeepsOwnedWhenSteamRemoveFails` |
| A-17 | C-3 空 token fail closed | `internal_token` 为空时 5 个写 RPC 全被 `PERMISSION_DENIED`，只读两接口照常 | `EmptyInternalTokenRejectsWriteCalls` |
| A-18 | 待回填发放可补发 | `--backfill-steam-items` 跑完后 `steam_item_id` 非 0；补发后退款/撤销能撤到物；重复跑不重复加物 | `Server/Services/Cosmetic/tests/` 4 个补发用例（含「补发后退款能撤物」） |

---

## 10. 明确不做

| # | 不做 | 原因 |
| --- | --- | --- |
| N-1 | 玩家间交易/挂单/撮合/定价/拍卖行 | D-V2-8006：转手在 Steam Community Market，8006 只对账 |
| N-2 | 记录市场买卖双方 | Valve 不保证提供；只记变化后持有人 |
| N-3 | 外观写 `item_instance` 或进背包/仓库 | 外观与道具分属 8006/8004 |
| N-4 | 目录入库/后台在线编辑目录 | 目录随内容包版本走，避免“配置漂移 + 版本回退” |
| N-5 | 历史版本目录回退 | S-01 |
| N-6 | 退款自动选“最该退的那笔”（按商品/订单精确定位） | proto 无 `grant_id`，当前只能取最近一笔；精确退款需加字段（P1） |
| N-7 | 8006 管理面（另开 AdminService） | 现有 3 类 caller + 同一 token 已覆盖误发回收/补跑，无需第二个鉴权面 |

---

## 11. 建议修正（C-1–C-4 已全部修复，`4196739`）

| # | 类型 | 原问题 | **实际落法（已修）** | 对应验收 |
| --- | --- | --- | --- | --- |
| C-1 | 退款幂等 | 仅按 `idempotency_key` 判重，同一退款单换 key 会再撤第二笔 | 新增迁移 `009_cosmetic_refund_ticket.sql`：`external_ref` 改可空、历史非退款动作归 `NULL`、加 `uk_cosmetic_refund_ticket (steam_id, external_ref)`；`ApplyRefund` 先走 `FindRefund(steam_id, external_ref)`，**命中即 `replayed=true` 返回首次 `grant_id`/`state`**；并发由唯一键兜底，落库冲突后再查一次首次结果，绝不再撤第二笔 | A-16、A-13 |
| C-2 | 退款撤物 | 退款只改本地状态，Steam 侧不回收 | 撤销与退款统一走 `RemoveSteamItemFor`：**先 Steam `RemoveItem`**，失败 → `-7` 且**不落状态**（仍 OWNED）；`steam_item_id=0` 视为 Steam 无物品可撤，仅改本地镜像并告警 | A-12、A-16 |
| C-3 | 空 token 放行 | `internal_token` 为空时只校验 `x-endless-caller` | `CosmeticCallGuard` **fail closed**：token 为空时写 RPC 一律拒绝（`PERMISSION_DENIED` / `CALLER_NOT_ALLOWED`），只读 RPC 不受影响；启动打 error 日志 | A-17、A-11 |
| C-4 | 依赖声明 | `dependencies` 含 Redis，实现只用 MySQL | `service_config.json` 改为 `["MySQL"]`，声明与实现一致 | — |

> 修复提交同时更新了 `Server/BUILD.md`（退款幂等/撤物/token/依赖四处表述），旧版清单里“C-1 需同步修正 BUILD.md”一条已闭环。**残余风险只剩 §8-3（`steam_item_id=0` 无补发路径），不在 C-1–C-4 范围内。**

---

## 12. 参考

| 文档/文件 | 引用点 |
| --- | --- |
| 《V2 服务边界文档》v1.7 | §2.2 现状与目标、§3 8006 行、§5 M-V2-06–09 |
| 《概要设计增补：4 人联机爬塔与赛季无限塔层》v1.13 | §3.8 道具与经济结构、§5.7 外观与市场、§6.2 契约变更 |
| `Server/Common/proto/cosmetic.proto` | 7 RPC、`CosmeticState`、字段编号 |
| `Server/Services/Cosmetic/**` | 实现口径（本文 S-01–S-19） |
| `DataLayer/MySQL/migrations/008_cosmetic_service.sql` | 3 张表 |
| `DataLayer/MySQL/migrations/009_cosmetic_refund_ticket.sql` | 退款单号唯一键 `uk_cosmetic_refund_ticket`、`external_ref` 可空 |
| `Server/BUILD.md` | 8006 实现说明（C-1–C-4 表述已对齐） |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-23 | 首版：按 `e7a49bd` 实现固化 13 条最小口径（S-01–S-13）+ 6 条补充（S-14–S-19）；补调用方矩阵、三张表职责、错误码（含 `-7/-9/-43` 与 `PERMISSION_DENIED` 双风格）、目录/Steam 空缺 4 项、验收 16 项；登记 C-1–C-4 四处建议修正。不改 proto/schema | 架构 |
| v1.1 | 2026-12-23 | 按 `4196739` 把 C-1–C-4 标为已修并写清落法：C-1 迁移 `009` 唯一键 + `FindRefund` 命中即 `replayed`；C-2 退款/撤销统一先 `RemoveItem`、失败 `-7` 不落状态；C-3 空 token fail closed；C-4 依赖只留 MySQL。同步 S-07/S-10/S-11/S-13、表职责、错误码、幂等表、参考；验收补 A-16 回归与 A-17（共 17 项）、单测 28。**§8-3（`steam_item_id=0` 无补发路径）保留为缺口并补风险说明：接 SDK 后早期发放不会自动回填** | 架构 |
| v1.2 | 2026-12-23 | §8-3 关闭：`steam_item_id=0` 待回填发放由 `CosmeticService --backfill-steam-items`（迁移 `012`，4 个用例含“补发后退款能撤物”）补发；同步 S-05、§8 表与闭环说明、新增验收 A-18、§1 第 7 条。剩余空缺：8-1 目录文件、8-2 SDK 接入 | 架构 |
