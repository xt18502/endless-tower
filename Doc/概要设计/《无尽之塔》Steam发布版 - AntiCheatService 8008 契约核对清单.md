# 《无尽之塔》Steam发布版 - AntiCheatService 8008 契约核对清单

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.1 |
| 日期 | 2026-12-22 |
| 状态 | 管理面契约已落 `anti_cheat.proto`；对外 V2 RPC 仍为方案；服务端待按本文实现 |
| 文档类型 | 契约核对清单（调用方限制 / 状态流转 / 幂等 / 错误码） |
| 基线 | 《V2 服务边界文档》v1.6（D-V2-8008-01、D-ADMIN-8008-01）、联机增补 §5.8/§6.2、`DataLayer/MySQL/schema.sql` |
| 实际 proto | `Server/Common/proto/anti_cheat.proto`：对外 `AntiCheatService` 4 RPC（骨架）+ 管理面 `AntiCheatAdminService` 2 RPC（2026-12-22 新增） |
| 覆盖范围 | 8008 的举报工单与处罚：管理面 RPC、枚举、错误码、调用方限制、状态流转、幂等与审计 |
| 不在范围 | 举报证据采集实现（DS 事件流）、`report_ticket`/`report_evidence`/`matchmaking_restriction` 建表（按联机增补 §6.3 另行评审）、运营后台前端 |

---

## 1. 结论

1. 8008 暴露**两个 service、同进程同端口 8008**：对外 `AntiCheatService`（客户端经网关、DS、8003/8005 只读）与**管理面 `AntiCheatAdminService`（仅运营后台）**；不新增第 9 个进程或新端口。
2. 管理面只有 2 个 RPC：`UpdateReportTicketStatus`（改工单状态）、`ApplyPunishment`（施加处罚）。**不开放**玩家数据读取、道具补偿、榜单删除、Steam 举报代提交。
3. 调用方限制是**双条件**：gRPC metadata `x-admin-token`（运营服务账号 token）+ 来源 IP 白名单，两者同时命中才放行；token 不进消息体、不进日志。
4. 工单状态机固定为 `PENDING → IN_REVIEW → RESOLVED/REJECTED → APPEALING → UPHELD/OVERTURNED → CLOSED`，非法迁移直接拒绝，不做部分更新；`OVERTURNED` 必须联动撤销处罚。
5. 两个写 RPC **强制 `idempotency_key`**：同 key 同请求体返回首次结果并置 `replayed=true`，同 key 不同请求体返回 `IDEMPOTENCY_CONFLICT`。
6. 新增 6 个错误码，从 `-38` 起顺序编号（现有实现已用到 `-37`，`-14`/`-15` 已被占用）；其余错误复用现有码，不新增同义码。

---

## 2. RPC 清单

### 2.1 对外 `AntiCheatService`（骨架 4 个，V2 计划 3 个未落）

| # | RPC | 调用方 | 状态 | 说明 |
| --- | --- | --- | --- | --- |
| 1 | `ReportPlayerAction` | DS、8003 | 骨架已注册 | 行为上报，异步，不进战斗热路径 |
| 2 | `CheckPlayerStatus` | 8003/8005/8007 | 骨架已注册 | 封禁/可疑/违规次数只读 |
| 3 | `ReportCheater` | 客户端（经网关）、8003 | 骨架已注册 | 旧举报入口，V2 由 `SubmitReport` 取代，保留兼容窗口 |
| 4 | `GetViolationRecords` | 运营只读、客服 | 骨架已注册 | 违规记录只读 |
| 5 | `SubmitReport` | 客户端（经网关） | **未落 proto** | 三入口统一受理；四类举报；证据服务端取 |
| 6 | `GetReportStatus` | 客户端（经网关） | **未落 proto** | 举报人查询，匿名化，不暴露处罚细节 |
| 7 | `SubmitAppeal` | 客户端（经网关） | **未落 proto** | 处罚后 7 天内一次 |

> 5–7 的字段方案见联机增补 §5.8/§6.2，本文不重复；**管理面不得成为它们的替代入口**（运营不能替玩家提交举报）。

### 2.2 管理面 `AntiCheatAdminService`（已落 proto）

| # | RPC | 调用方 | 请求字段 | 响应字段 | 关键约束 |
| --- | --- | --- | --- | --- | --- |
| 1 | `UpdateReportTicketStatus` | **仅运营后台** | `report_id`、`new_status`、`expected_status`（CAS，`UNSPECIFIED`=不校验）、`operator_id`、`reason`、`idempotency_key` | `error_code`、`report_id`、`status`、`updated_at`、`replayed` | 迁移必须合法；`reason` 必填；只改工单状态，不写处罚 |
| 2 | `ApplyPunishment` | **仅运营后台** | `target_steam_id`、`punishment_type`、`reason`、`source_report_id`（0=无来源）、`duration_seconds`（0=永久，仅封禁允许）、`operator_id`、`idempotency_key` | `error_code`、`punishment_id`、`target_steam_id`、`punishment_type`、`expires_at`（0=永久）、`appeal_deadline`、`replayed` | 处罚事实只由 8008 写；执行侧只读；同类型处罚生效期内不可叠加 |

**服务级鉴权声明**（写在 proto 注释里，实现必须一致）：缺 token/错 token → `ADMIN_AUTH_FAILED`；IP 未命中 → `ADMIN_IP_NOT_ALLOWED`；客户端与服务间调用一律拒绝。

---

## 3. 调用方限制

### 3.1 调用矩阵

| 调用方 | `AntiCheatService`（对外） | `AntiCheatAdminService`（管理面） |
| --- | --- | --- |
| 客户端（经网关） | 允许：`ReportCheater`/`SubmitReport`/`GetReportStatus`/`SubmitAppeal` | **禁止**（`INSUFFICIENT_PERMISSIONS`） |
| DS | 允许：`ReportPlayerAction`/遥测上报 | **禁止** |
| 8003 TowerClimb | 允许：`CheckPlayerStatus` 只读；冷却/拉黑**读表不读 RPC** | **禁止** |
| 8005 Season | 允许：`CheckRunEligibility` 类只读资格 | **禁止** |
| 8007 Steam | 允许：只读展示（封禁状态） | **禁止** |
| 8001/8002/8004/8006 | 不调 8008 | **禁止** |
| 运营后台（控制台 / 内部 BFF 服务账号） | 只读查询可按需开放 | **唯一允许方** |

**结论**：管理面没有“内部服务也能调”的例外。任何 8001–8007 需要处置结果时，只能读 8008 已写的事实表（`matchmaking_restriction`、`player_anti_cheat_status`），不能反向写。

### 3.2 鉴权实现要求

| # | 要求 | 说明 |
| --- | --- | --- |
| AU-1 | 管理面用**独立 gRPC interceptor**，不与对外 service 共用鉴权链 | 避免对外放宽时顺带放宽管理面 |
| AU-2 | `x-admin-token` 从 metadata 取，**不接受消息体字段** | 防止 token 进业务日志、链路追踪与错误回显 |
| AU-3 | token 校验：存在性 → 有效期 → 服务账号绑定 → 权限范围（仅 admin:report / admin:punish 两类） | 校验失败统一返回 `ADMIN_AUTH_FAILED`，不回显具体失败环节 |
| AU-4 | IP 白名单：按来源 IP（网关透传时取可信 `x-forwarded-for` 首跳，且只信任已登记代理）校验 | 未命中返回 `ADMIN_IP_NOT_ALLOWED`；白名单变更需双人审批并写审计 |
| AU-5 | 管理面**不暴露在公网监听地址**；与对外 service 分端口路由/分网段 | 网关不得透传 `x-admin-token` 到公网入口 |
| AU-6 | 每次调用记录 `operator_id`、服务账号、来源 IP、请求摘要（不含 token）、结果码、耗时 | 只追加；异常频次（鉴权失败/非法迁移）触发告警 |
| AU-7 | token 轮换：支持双 token 并行窗口，便于运营侧无感切换 | 过期 token 立即失效并告警 |

### 3.3 配置项（`Server/Config/service_config.json`）

| 配置键 | 含义 |
| --- | --- |
| `anticheat.admin.enabled` | 管理面总开关，默认 `false`；未配置白名单时禁止开启 |
| `anticheat.admin.ip_whitelist[]` | 允许来源 IP/CIDR |
| `anticheat.admin.token_ttl_seconds` | token 有效期 |
| `anticheat.admin.cooldown_max_seconds` | `MATCHMAKING_COOLDOWN` 时长上限（本文不写死数值） |
| `anticheat.admin.idempotency_ttl_days` | 幂等记录保留天数 |

---

## 4. 枚举与字段编号

### 4.1 `ReportTicketStatus`

| 值 | 名称 | 语义 | 是否终态 |
| --- | --- | --- | --- |
| 0 | `REPORT_TICKET_STATUS_UNSPECIFIED` | 未指定；**仅用于 `expected_status` 表示不校验**，不得作为 `new_status` | — |
| 1 | `REPORT_TICKET_STATUS_PENDING` | 已受理，待人工 | 否 |
| 2 | `REPORT_TICKET_STATUS_IN_REVIEW` | 人工复核中 | 否 |
| 3 | `REPORT_TICKET_STATUS_RESOLVED` | 认定成立并已处置 | 否 |
| 4 | `REPORT_TICKET_STATUS_REJECTED` | 认定不成立 | 否 |
| 5 | `REPORT_TICKET_STATUS_APPEALING` | 申诉中 | 否 |
| 6 | `REPORT_TICKET_STATUS_UPHELD` | 申诉驳回，维持原判定 | 否 |
| 7 | `REPORT_TICKET_STATUS_OVERTURNED` | 申诉成立，已撤销处置 | 否 |
| 8 | `REPORT_TICKET_STATUS_CLOSED` | 归档关闭 | **是** |

### 4.2 `PunishmentType`

| 值 | 名称 | 语义 | 写入 | 生效方 |
| --- | --- | --- | --- | --- |
| 0 | `PUNISHMENT_TYPE_UNSPECIFIED` | 未指定，**不得作为请求值** | — | — |
| 1 | `PUNISHMENT_TYPE_WARNING` | 警告，仅留档 + 站内通知 | `violation_records`（`confirmed=1`） | 无强约束 |
| 2 | `PUNISHMENT_TYPE_MATCHMAKING_COOLDOWN` | 临时匹配冷却 | `matchmaking_restriction` | 8003 只读执行 |
| 3 | `PUNISHMENT_TYPE_ACCOUNT_BAN` | 封禁（可限时） | `player_anti_cheat_status`（`banned`/`ban_time`/`ban_reason`） | 8003/8005/8007 只读 |

### 4.3 字段编号

| 消息 | 字段编号 |
| --- | --- |
| `UpdateReportTicketStatusRequest` | `report_id=1`、`new_status=2`、`expected_status=3`、`operator_id=4`、`reason=5`、`idempotency_key=6` |
| `UpdateReportTicketStatusResponse` | `error_code=1`、`report_id=2`、`status=3`、`updated_at=4`、`replayed=5` |
| `ApplyPunishmentRequest` | `target_steam_id=1`、`punishment_type=2`、`reason=3`、`source_report_id=4`、`duration_seconds=5`、`operator_id=6`、`idempotency_key=7` |
| `ApplyPunishmentResponse` | `error_code=1`、`punishment_id=2`、`target_steam_id=3`、`punishment_type=4`、`expires_at=5`、`appeal_deadline=6`、`replayed=7` |

### 4.4 字段级校验

| 字段 | 校验 | 失败码 |
| --- | --- | --- |
| `report_id` | 必填且存在 | `TICKET_NOT_FOUND` |
| `new_status` | 必须是非 0 合法状态 | `INVALID_PARAMETER` |
| `expected_status` | 非 0 时必须与库内一致 | `TICKET_STATE_CONFLICT` |
| `operator_id` | 必填，且与 token 绑定的服务账号一致 | `INVALID_PARAMETER` / `ADMIN_AUTH_FAILED` |
| `reason` | 必填，长度上限按配置；`WARNING` 可为空但必须留备注 | `INVALID_PARAMETER` |
| `idempotency_key` | 必填，长度 1–64 | `INVALID_PARAMETER` |
| `target_steam_id` | 必填，且为已登录过的账号 | `RESOURCE_NOT_FOUND` |
| `duration_seconds` | `COOLDOWN` 必填 >0 且 ≤ `cooldown_max_seconds`；`BAN` 允许 0（永久）；`WARNING` 忽略 | `INVALID_PARAMETER` |
| `source_report_id` | 非 0 时必须存在且与目标玩家一致 | `TICKET_NOT_FOUND` |
| `appeal_deadline` | 服务端计算：处罚生效时间 + 7 天（永久封禁同样给 7 天申诉窗口） | — |

---

## 5. 状态流转

### 5.1 允许迁移

| 当前 | 允许到 | 附加约束 |
| --- | --- | --- |
| `PENDING` | `IN_REVIEW`、`CLOSED` | 重复/无效举报可直接 `CLOSED` |
| `IN_REVIEW` | `RESOLVED`、`REJECTED`、`CLOSED` | `RESOLVED` 必须在同批 `ApplyPunishment`，或 `reason` 写明“不处罚”理由 |
| `RESOLVED` | `APPEALING`、`CLOSED` | `APPEALING` 只能由 `SubmitAppeal` 触发（7 天内）或运营代录 |
| `APPEALING` | `UPHELD`、`OVERTURNED`、`CLOSED` | `OVERTURNED` 必须联动撤销处罚 |
| `REJECTED` / `UPHELD` / `OVERTURNED` | `CLOSED` | 仅归档 |
| `CLOSED` | — | 终态；改判只能新建工单并引用原 `report_id` |

### 5.2 拒绝口径

- 回退（如 `RESOLVED → IN_REVIEW`）、跨级（如 `PENDING → RESOLVED`）、终态再改一律 `TICKET_STATE_CONFLICT`。
- 拒绝时**不写任何字段**（含 `handled_at`），事务内校验通过才更新。
- 同一 `report_id` 并发改状态时，以 `expected_status` 的 CAS 成功者为唯一生效者，另一方返回 `TICKET_STATE_CONFLICT`。

### 5.3 与处罚的联动

| 触发 | 联动 |
| --- | --- |
| `IN_REVIEW → RESOLVED` | 必须有 `ApplyPunishment` 记录（`source_report_id` = 本工单）或明确的不处罚理由 |
| `ApplyPunishment` 成功 | 若带 `source_report_id`，不自动改工单状态，由运营显式改，避免隐式状态跳变 |
| `APPEALING → OVERTURNED` | 撤销该工单关联的全部处罚：`banned=0` 保留原因快照；冷却立即失效并删 Redis 镜像；写审计 |
| `RESOLVED/APPEALING → CLOSED` | 不撤销处罚，处罚按自身 `expires_at` 到期 |

---

## 6. 幂等与并发

### 6.1 规则

| 场景 | 结果 |
| --- | --- |
| 同 `(服务账号, idempotency_key)` + 同请求体 | 返回首次结果，`replayed=true`；不重复写工单/处罚/审计 |
| 同 `(服务账号, idempotency_key)` + 不同请求体 | `IDEMPOTENCY_CONFLICT`；不落任何写入 |
| 同 key 不同服务账号 | 视为不同请求（key 作用域按账号隔离），不做跨账号去重 |
| 工单已处于 `new_status` | 幂等成功（`replayed=true`），不报 `TICKET_STATE_CONFLICT` |
| `ApplyPunishment` 已生效后再重试 | 返回原 `punishment_id` 与 `expires_at`，不新建处罚 |
| 处罚写库成功、下游（通知/Redis 镜像）失败 | 处罚事实视为成功；下游 outbox 重试；不回滚处罚 |

### 6.2 幂等记录存储

| 项 | 要求 |
| --- | --- |
| 表 | `admin_idempotency`（新增，只增不改） |
| 主键 | `(service_account, idempotency_key)` |
| 字段 | `request_hash`、`rpc_name`、`response_blob`、`created_at`、`expires_at` |
| 保留期 | `anticheat.admin.idempotency_ttl_days`，默认 ≥ 90 天（覆盖申诉窗口） |
| 事务 | 幂等占位与业务写入同一事务；占位失败即整笔失败 |

### 6.3 并发与重试约定

- 运营侧重试必须复用同一 `idempotency_key`；新建 key 视为新操作，可能产生第二条处罚（由 `PUNISHMENT_CONFLICT` 兜底）。
- 服务端不做自动重试；客户端（运营后台）超时重试时安全。
- 处罚与工单更新**不合并为跨 RPC 事务**：先处罚、后改状态，或反之，均允许；一致性由 `source_report_id` 与状态机约束保证。

---

## 7. 错误码

现有基础码（`Server/Common/include/CommonDef.h`）中与本文相关的前 10 个：`SUCCESS=0`、`FAILED=-1`、`INVALID_PARAMETER=-2`、`DATABASE_ERROR=-3`、`REDIS_ERROR=-4`、`RPC_ERROR=-5`、`UNAUTHORIZED=-6`、`SERVICE_UNAVAILABLE=-7`、`INVALID_REQUEST=-8`、`RESOURCE_NOT_FOUND=-9`、`INSUFFICIENT_PERMISSIONS=-10`。

**当前实现已用到 `-37`**（`REPORT_EVIDENCE_INVALID=-32` … `ITEM_NOT_USABLE=-37`），其中 `VERSION_CONFLICT=-14`、`ITEMS_INSUFFICIENT=-15` 已被占用。管理面**从 `-38` 起顺序编号**，不占用既有值、不插空复用：

| 错误码 | 值 | 语义 | 典型触发 |
| --- | --- | --- | --- |
| `ADMIN_AUTH_FAILED` | -38 | token 缺失/错误/过期/权限范围不符 | 裸调、token 轮换期用旧 token |
| `ADMIN_IP_NOT_ALLOWED` | -39 | 来源 IP 不在白名单 | 办公网外调用、代理透传异常 |
| `TICKET_NOT_FOUND` | -40 | `report_id` 不存在（或 `source_report_id` 不符） | 脏数据、跨工单引用 |
| `TICKET_STATE_CONFLICT` | -41 | 非法迁移或 CAS 失败 | 双人同改、跳过复核直接结案 |
| `PUNISHMENT_CONFLICT` | -42 | 同类型处罚仍在生效 | 重复封禁、冷却叠加 |
| `IDEMPOTENCY_CONFLICT` | -43 | 同 key 不同请求体 | 运营改参数后复用旧 key |

**口径**：

- 非管理面调用方（客户端/DS/其他服务）→ 复用 `INSUFFICIENT_PERMISSIONS`（-10），**不新增** `CALLER_NOT_ALLOWED` 同义码。
- **不复用通用码**：`VERSION_CONFLICT(-14)` 是通用乐观锁冲突，管理面工单 CAS 失败统一返回 `TICKET_STATE_CONFLICT(-41)`；`ITEMS_INSUFFICIENT(-15)` 属道具域，管理面不使用。
- `UNIMPLEMENTED` 不得作为业务返回；未实现期间必须返回结构化错误码。
- 鉴权失败不回显具体失败环节（token 过期 / IP 不符只体现在错误码，不回显白名单内容）。

---

## 8. 与当前骨架的差异

| # | 当前骨架 | 目标契约 | 风险 | 处置 |
| --- | --- | --- | --- | --- |
| D-01 | 无管理面 service | `AntiCheatAdminService` 2 RPC | 运营靠 SQL 直接改库，无审计 | 按本文实现，禁止绕过 |
| D-02 | 无鉴权 interceptor | token + IP 白名单双条件 | 管理面裸奔可任意封禁 | 独立 interceptor + 分网段 |
| D-03 | 无 `report_ticket` 表 | 工单状态机落表 | 状态无处持久化 | 建表按联机增补 §6.3 评审，本文不改 schema |
| D-04 | 无 `matchmaking_restriction` | 冷却写表 + Redis 镜像 | 冷却无法执行 | 同 M-V2-12/M-V2-13 |
| D-05 | 无幂等表/审计 | `admin_idempotency` + 操作审计 | 重试重复处罚、争议无法追溯 | M-V2-13 |
| D-06 | 无“处罚撤销”语义 | `OVERTURNED` 联动撤销 | 撤销只改工单不改处罚 | 同事务撤销 + 审计 |

---

## 9. 验收口径

| # | 验收项 | 判据 |
| --- | --- | --- |
| A-01 | 调用方限制 | 无 token、错 token、非白名单 IP、客户端直连、8001–8007 调用全部被拒，且返回对应错误码 |
| A-02 | 状态机 | 6 类合法迁移全部成功；回退/跨级/终态再改全部 `TICKET_STATE_CONFLICT` 且库内无变化 |
| A-03 | 处罚生效 | `COOLDOWN` 写库后 8003 下次匹配即生效；`BAN` 后 `CheckPlayerStatus` 返回 `banned=true`；`WARNING` 不进冷却/封禁 |
| A-04 | 幂等 | 同 key 重放 10 次只产生 1 条工单变更/处罚，`replayed=true`；改请求体后同 key 返回 `IDEMPOTENCY_CONFLICT` |
| A-05 | 撤销联动 | `OVERTURNED` 后封禁解除、冷却失效、Redis 镜像清除，审计可查 |
| A-06 | 审计 | 每次调用可按 `operator_id`/时间/IP 检索；token 不出现在任何日志 |
| A-07 | 越权隔离 | 关闭管理面开关后，管理面端口不可达；对外 service 不受影响 |
| A-08 | 错误码 | 无 `UNIMPLEMENTED` 业务返回；新增 6 码均有对应用例 |

---

## 10. 明确不做

| # | 不做 | 原因 |
| --- | --- | --- |
| N-1 | 用管理面查玩家数据/道具/战绩 | 只做工单与处罚，避免管理面变成后门读取 |
| N-2 | 用管理面写道具、榜单、进度 | 违反数据所有权（8004/8005/8003） |
| N-3 | 代玩家提交 Steam 举报 | 客户端唤起 Overlay，8007/8008 不代提交 |
| N-4 | 批量封禁脚本/免审白名单 | 审计与双人审批要求；批量走工单逐条处理 |
| N-5 | 管理面直接改 `player_blocklist` | 拉黑归 8003 |
| N-6 | 开放管理面给内部服务账号（非运营） | 调用方唯一：运营后台 |

---

## 11. 不改动的范围

- 不改 `DataLayer/MySQL/schema.sql`；`report_ticket`、`report_evidence`、`matchmaking_restriction`、`admin_idempotency` 建表按联机增补 §6.3 另行评审。
- 不改其他 **7 份** proto（`anti_cheat.proto` 之外共 8 份，其中 `trading.proto` 已下线不计入）；对外 `AntiCheatService` 的 V2 RPC 仍按联机增补 §6.2 推进。
- 8003/8005/8007 只读 8008 事实的约束不变，本文不新增跨服务写路径。

---

## 12. 参考

| 文档 | 引用点 |
| --- | --- |
| 《V2 服务边界文档》v1.6 | §2.4 举报边界、§2.5 运营后台管理面（D-ADMIN-8008-01）、§5 M-V2-13、§7 V2-R17 |
| 《概要设计增补：4 人联机爬塔与赛季无限塔层》v1.12 | §5.8 举报/拉黑/冷却（含管理面 RPC 行）、§6.2 `anti_cheat.proto` 变更、§6.3 表、R-30–R-33 |
| `Server/Common/proto/anti_cheat.proto` | 管理面 service、两个枚举、四个消息 |
| `Server/Common/include/CommonDef.h` | 现有错误码区间（0 至 -10） |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-22 | 初稿：8008 管理面契约定稿——`AntiCheatAdminService` 2 RPC（改工单状态、施加处罚）、`ReportTicketStatus`/`PunishmentType` 枚举、6 个新错误码（**-38~-43**：现有实现已用到 -37，-14/-15 被 `VERSION_CONFLICT`/`ITEMS_INSUFFICIENT` 占用，故不插空复用）；写明调用方矩阵、token + IP 白名单、状态流转、幂等与审计、验收与不做项。契约已落 `anti_cheat.proto`；不改 schema 与其他 proto | 架构 |
| v1.1 | 2026-12-24 | 契约份数回调为 8：§11 由“不改其他 8 份 proto”改为“不改其他 7 份”（`trading.proto` 已下线）；管理面契约与错误码不变 | 架构 |
