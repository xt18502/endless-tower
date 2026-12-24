# 《无尽之塔》Steam发布版 - V2 服务边界文档

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.10 |
| 日期 | 2026-12-24 |
| 状态 | 已确认（8004 / 8006 边界决策；8008 运营管理面已定契约；塔门映射与配置占位口径已登记；契约份数 8 已对齐） |
| 文档类型 | 架构基线（服务边界 / 端口 / 契约归属 / 迁移顺序） |
| 基线 | 8 个独立 gRPC 进程（8001–8008）、`Server/Common/proto` 8 份契约（`trading.proto` 已下线）、`Server/Config/service_config.json`、`DataLayer/MySQL/schema.sql`、UE5.3 客户端 |
| 约束 | 本文只定义设计边界，**不修改任何 proto/schema/config 源码**；唯一例外：8008 管理面契约已按 2026-12-22 决定落到 `anti_cheat.proto`（见 §2.5）；实际改名与构建调整见 §5 迁移顺序 |

---

## 1. 目的与范围

本文固定 V2 的 8 进程边界、端口、数据所有权与契约归属，作为客户端、服务端、地图生成、联机爬塔与赛季榜单的共同基线。

本文只回答：

1. 8 个进程分别是谁、端口是多少、谁拥有哪类数据；
2. 8004 的身份与技能共鸣的归属；
3. 哪些契约/表受影响，迁移按什么顺序推进；
4. 与两份增补（联机爬塔、地图生成）的引用关系。

不在本文范围：具体 RPC 字段设计、表结构变更、代码实现与部署脚本。

---

## 2. 已确认决策：8004 与 8006

### 2.1 8004 身份（D-V2-8004）

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 8004 服务身份 | **ItemService（道具/背包/掉落/结算入库）** | **已确认（2026-12-21）** |
| 技能共鸣归属 | **并入 8002 SkillSystemService** | **已确认（2026-12-21）** |
| 端口 | **8004 不变** | **已确认（2026-12-21）** |
| 决策编号 | **D-V2-8004** | 已确认 |

**决策含义**：

- `SkillResonanceService` 不再作为独立进程；其职责（标签匹配、共鸣等级/加成、共鸣数据读取）迁入 8002，与技能标签、熟练度同域。
- 8004 改为 `ItemService`，成为道具实例、背包/装备、掉落快照与结算入库的**唯一写入方**。
- 端口仍为 8004；不新增第 9 个业务进程。
- `player_resonance` 表结构不变，归属方由 8004 改为 8002；8004 不再读写该表。
- 旧 `skill_resonance.proto` 契约退役，新增 `item.proto`（文件名以实际落码为准）；两者不并行提供同一批 RPC。

**仓库现状与目标差异**（截至本文日期）：

| 项 | 仓库现状 | 目标状态 | 处置 |
| --- | --- | --- | --- |
| `Server/Config/service_config.json` 8004 | `SkillResonanceService` | `ItemService` | 迁移 M-V2-03 改名，端口不变 |
| `Server/Common/include/CommonDef.h` 8004 常量 | `SKILL_RESONANCE` | `ITEM` | 迁移 M-V2-03 |
| `Server/Services/SkillResonance/` | 独立目标 | 迁入 `Services/SkillSystem` 或保留为 8002 子模块 | 迁移 M-V2-02 |
| `Server/Common/proto/skill_resonance.proto` | 独立契约 | 退役，不再新增调用方 | 迁移 M-V2-04 归档 |
| `Server/Common/proto/item.proto` | 不存在 | 新增（由联机增补定义） | 迁移 M-V2-01 |
| `DataLayer/MySQL/schema.sql` | `player_resonance` 存在，无 item 表 | 表结构不变；item 表由联机增补以“新增表”方式提出 | 不在本文改 schema |

**8004 覆盖范围（v1.4 补充）**：塔之石、塔之石碎片、消耗品、塔门碎片、邮件与道具流水；**三类成长材料**（塔之心核 `HEART_CORE`、技能秘典 `SKILL_TOME`、赛季材料 `SEASON_MATERIAL`）走独立材料页（不占消耗品 20 格/仓库 100 格，堆叠 999）；联机个人掉落按玩家独立快照（`loot_scope=PERSONAL`）；以上物品全部绑定，塔门碎片按 `(steam_id, tower_id, gate_id)` 唯一；邮件附件 30 天过期；赛季材料 `expires_at=赛季结束`，提前 7 天邮件。**掉落表按 P-14 档位规则**：蓝整石 3%、紫 1.2%，**金/红只出碎片、不得存在整石掉落路径**；整石保底只作用于蓝/紫档位，金/红走碎片保底，两池独立计数。详见联机增补 §3.8.1–§3.8.7。

### 2.2 8006 身份（D-V2-8006）

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 8006 服务身份 | **`CosmeticService`：Steam 外观库存与市场**（外观目录、Steam Inventory 发放/撤销、市场成交对账、退款同步） | **已确认（2026-12-21）** |
| 玩家交易 | **不做**：无挂单、无撮合、无拍卖行、无游戏内定价、无 RMT 通道 | **已确认（2026-12-21）** |
| 端口 | **8006 不变** | **已确认（2026-12-21）** |
| 决策编号 | **D-V2-8006** | 已确认 |
| 替代关系 | 原 `TradingService` 与 `trading.proto` 退役；新增 `cosmetic.proto` | 兼容窗口一个赛季 |

**决策含义**：

- 外观（皮肤、武器外观、宠物外观等纯表现内容）由 Steam Inventory 承载，8006 是**唯一**调用 Steam Inventory / MicroTxn / 退款回调的服务。
- 玩家之间的外观转手由 **Steam Community Market（Valve）** 完成；8006 只做库存变化对账，不参与撮合、不定价、不抽成、不记录买卖双方。
- 游戏内道具（塔之石、碎片、消耗品、塔门碎片、邮件）继续归 8004；**8004 与 8006 不互写对方物品**，跨域由 8003 编排。
- 外观不进入战力、掉落权重、进度与榜单计算；退款撤销只改外观状态，不回滚游戏内数值。
- 端口仍为 8006；不新增第 9 个业务进程。

**仓库现状与目标差异**：

| 项 | 仓库现状 | 目标状态 | 处置 |
| --- | --- | --- | --- |
| `Server/Config/service_config.json` 8006 | `TradingService` | `CosmeticService` | 迁移 M-V2-07 改名，端口不变 |
| `Server/Common/include/CommonDef.h` 8006 常量 | `TRADING` | `COSMETIC` | 迁移 M-V2-07 |
| `Server/Services/Trading/` | 自由交易目标 | 改为外观库存与市场模块（Steam Inventory 适配层） | 迁移 M-V2-07 |
| `Server/Common/proto/trading.proto` | 独立契约（挂单/成交） | **已删除（2026-12-24）** | `cosmetic.proto` 已补（fix/contract-inventory）；`trading.proto` 与 `Server/Services/Trading/` 一并下线，不设兼容窗口 |
| Steamworks 接入 | 未接入 Inventory/MicroTxn | 8006 独占；沙箱与生产隔离 | 迁移 M-V2-08 |

### 2.3 匹配池归属（D-MM-01）

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 队列归属 | **8003 TowerClimb 进程内的 `MatchmakingModule`**，暴露 `MatchmakingService` gRPC（同进程/复用 8003 端口） | 已确认（2026-12-21） |
| 是否新增进程 | **否**，不新增第 9 个业务进程 | 已确认 |
| 队列状态 | **Redis 权威**（`mm:queue:*`、`mm:ticket:*`）；进程内存只做可重建索引 | 已确认 |
| 匹配行为 | 塔前匹配、1–4 人自选、满员才开、1 人直接单人；超时三选一、不自动降人数 | 已确认 |
| 可匹配范围 | 固定塔/赛季有限塔可匹配；**无限塔仅好友组队、DLC 塔仅邀请**，均不入队 | 已确认 |
| 重启恢复 | Redis + `lease` 续租 + cleaner 摘除 + 启动 rehydrate | 已确认 |

**边界**：8003 的匹配不直连 DS；匹配成功后走既有 Run 编排与 `AllocationPort`（§5）。客户端不得指定成员、起始层、ticket。详见联机增补 §2.3.1。

### 2.4 举报受理边界（D-V2-8008-01）

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 受理与证据 | **8008**：统一受理三入口，四类举报，证据取 DS 事件流/战斗日志，不要求录像 | 已确认（2026-12-21） |
| 自动处罚 | **8008 判定并写 `matchmaking_restriction`**；仅确认的挂机/掉线滥用 → 临时匹配冷却 | 已确认 |
| 拉黑名单 | **8003** `player_blocklist`：匹配/邀请生效；8008 只读关联；8007 只读展示 | 已确认 |
| Steam 举报 | 客户端唤起 Steam Overlay/资料页；8007 不代提交；8008 不感知 Valve 结果 | 已确认 |
| 申诉 | 8008，7 天内一次 | 已确认 |

**边界**：8008 不写队列、不改 Party/Run；8003 不做举报判定、不自动封禁；拉黑不改 Steam 好友关系。详见联机增补 §5.8。

### 2.5 运营后台管理面（D-ADMIN-8008-01）

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 管理面形态 | 同一 `anti_cheat.proto` 内新增**独立 service `AntiCheatAdminService`**，与 `AntiCheatService` 同进程同端口 8008，**不新增进程/端口**；鉴权策略与对外 service 分离 | 已定（2026-12-22） |
| 管理面能力 | 只有 2 个 RPC：`UpdateReportTicketStatus`（改工单状态）、`ApplyPunishment`（施加处罚）。不开放玩家数据读取、道具/进度/榜单写入 | 已定 |
| 调用方 | **只允许运营后台**（运营控制台/内部 BFF 的运营服务账号）。客户端、DS、8001–8007 业务进程、网关匿名流量**一律不可调用** | 已定 |
| 鉴权方式 | gRPC metadata **`x-admin-token` + 来源 IP 白名单**，两者同时命中才放行；token **不放消息体**，避免进日志与轨迹 | 已定 |
| 拒绝错误码 | token 缺失/错误/过期 → `ADMIN_AUTH_FAILED`；IP 未命中 → `ADMIN_IP_NOT_ALLOWED`；非管理面调用方 → `INSUFFICIENT_PERMISSIONS` | 已定（编号见 §2.5.4） |
| 幂等 | 两个 RPC 都必须带 `idempotency_key`；同 key 同请求体 → 返回首次结果并置 `replayed=true`；同 key 不同请求体 → `IDEMPOTENCY_CONFLICT` | 已定 |
| 并发控制 | `UpdateReportTicketStatus` 带 `expected_status` 做 CAS；`UNSPECIFIED` 表示不校验（仅运营批量修数用） | 已定 |
| 审计 | 每次调用落 `operator_id`、来源 IP、请求摘要、结果与时间；只追加不覆盖，保留期与反作弊审计一致 | 已定 |
| 越权边界 | 8008 管理面**只写举报工单与处罚事实**；拉黑 `player_blocklist` 仍归 8003，道具归 8004，榜单归 8005，Steam 举报仍由客户端唤起 | 已定 |

#### 2.5.1 工单状态流转

```
PENDING ──► IN_REVIEW ──► RESOLVED ──► APPEALING ──► UPHELD
   │            │            │                          │
   │            ├──► REJECTED│                          └──► OVERTURNED
   └────────────┴────────────┴──────────────► CLOSED（终态）
```

| 当前状态 | 允许迁移到 | 约束 |
| --- | --- | --- |
| `PENDING` | `IN_REVIEW`、`CLOSED` | 受理后进人工复核；重复/无效举报可直接关 |
| `IN_REVIEW` | `RESOLVED`、`REJECTED`、`CLOSED` | 判成立 → `RESOLVED`，必须在同批给出处罚（`ApplyPunishment`）或写明不处罚理由；判不成立 → `REJECTED` |
| `RESOLVED` | `APPEALING`、`CLOSED` | 处罚生效后 7 天内玩家可申诉（`SubmitAppeal`），进入 `APPEALING` |
| `APPEALING` | `UPHELD`、`OVERTURNED`、`CLOSED` | `OVERTURNED` 必须联动撤销对应处罚，不允许只改工单不改处罚 |
| `REJECTED`、`UPHELD`、`OVERTURNED` | `CLOSED` | 仅归档 |
| `CLOSED` | — | 终态不可回退；需改判只能新建工单并引用原 `report_id` |

**非法迁移**（含回退、跨级、终态再改）一律返回 `TICKET_STATE_CONFLICT`，不做“尽力而为”的部分更新。

#### 2.5.2 处罚类型与生效面

| `PunishmentType` | 8008 写入 | 生效方 | `duration_seconds` |
| --- | --- | --- | --- |
| `WARNING` | `violation_records`（`confirmed=1`）+ 站内通知 | 无强约束，仅留档 | 忽略（传 0） |
| `MATCHMAKING_COOLDOWN` | `matchmaking_restriction`（MySQL 持久 + Redis TTL 镜像） | **8003 只读执行**（匹配/邀请/开局校验） | **必填且 > 0**；上限取运营配置，本文不写死 |
| `ACCOUNT_BAN` | `player_anti_cheat_status`（`banned`/`ban_time`/`ban_reason`） | 8003（准备检查）、8005（写榜前资格）、8007（展示）只读 | `0` = 永久；`>0` = 限时 |

- 处罚只由 8008 写事实，执行侧一律只读；**8008 不直接改匹配队列、不改 Run/Party、不删榜单条目**。
- 同一玩家同类型处罚若已有生效中的记录，再次施加返回 `PUNISHMENT_CONFLICT`；要延长只能等前一条失效或由更高权限改判。
- 申诉成立（`OVERTURNED`）时撤销处罚：`ACCOUNT_BAN` 置 `banned=0` 并保留原因快照；`MATCHMAKING_COOLDOWN` 立即失效并删 Redis 镜像。

#### 2.5.3 幂等与重放

| 场景 | 行为 |
| --- | --- |
| 同 `idempotency_key` + 同请求体 | 返回首次结果，`replayed=true`，不重复写工单/处罚/审计 |
| 同 `idempotency_key` + 不同请求体 | `IDEMPOTENCY_CONFLICT`，不落任何写入 |
| 运营重复点击/网络重试 | 由运营侧复用同一 key；服务端按 `(caller_service_account, idempotency_key)` 去重，不复用他人 key |
| 工单已处于目标状态 | 幂等成功（`replayed=true`），不报 `TICKET_STATE_CONFLICT`，便于安全重试 |
| 处罚写入成功但下游通知失败 | 处罚事实已落库即为成功；通知走 outbox 重试，不回滚处罚 |

#### 2.5.4 错误码编号

`Server/Common/include/CommonDef.h` 的负数区间已被现有实现用到 **-37**（`REPORT_EVIDENCE_INVALID=-32` … `ITEM_NOT_USABLE=-37`；`VERSION_CONFLICT=-14`、`ITEMS_INSUFFICIENT=-15` 已被占用）。管理面六个错误码从 **-38** 起顺序编号，不占用既有值、不插空复用：

| 错误码 | 值 | 语义 |
| --- | --- | --- |
| `ADMIN_AUTH_FAILED` | -38 | 管理面 token 缺失/错误/过期/权限范围不符 |
| `ADMIN_IP_NOT_ALLOWED` | -39 | 来源 IP 不在白名单 |
| `TICKET_NOT_FOUND` | -40 | `report_id` 不存在（或 `source_report_id` 不符） |
| `TICKET_STATE_CONFLICT` | -41 | 非法状态迁移，或 `expected_status` 与库内不一致 |
| `PUNISHMENT_CONFLICT` | -42 | 同类型处罚仍在生效 |
| `IDEMPOTENCY_CONFLICT` | -43 | 同 key 不同请求体 |

> 与现有码的关系：`VERSION_CONFLICT(-14)` 是通用乐观锁冲突，**管理面不复用**，工单 CAS 失败统一返回 `TICKET_STATE_CONFLICT(-41)`；`ITEMS_INSUFFICIENT(-15)` 属道具域，与管理面无关。

### 2.6 塔门归属映射（D-V2-GATE-01，2026-12-24）

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 映射键 | 塔门定义**按 `tower_id` 分组**；`gate_id` 只在所属塔内唯一，不跨塔复用 | 已确认 |
| 数据来源 | **配置表驱动**：塔门清单随内容/配置包下发，由 8004 启动时加载；代码不得写死 `gate_id` 集合或塔门数量 | 已确认 |
| 归属校验（8004） | 解锁时按 `tower_id` 查配置门号；请求 `gate_id` 与该映射不一致、或该塔未收录 → 返回 **`GATE_NOT_OWNED_BY_TOWER(-44)`**，**不落库、不扣碎片**。`GATE_SHARD_MISMATCH(-21)` 仍只表示“碎片实例与目标塔门不符/跨塔使用”，两者不混用 | 已确认 |
| 8003 解析（`IsGateOpen` / `SeedGate`） | 两者都按 `tower_id` 解析配置门号，**删除写死的 `gate_id = 1`**；配置缺失或解析失败时 **fail-closed**：`IsGateOpen` 返回未开启，`SeedGate` 不写入任何行 | 已确认 |
| 数据落点 | `tower_gate_unlock` 的复合主键 `(steam_id, tower_id, gate_id)` 不变；唯一性与跨塔约束沿用联机增补 B-3/B-4 | 已确认 |
| 契约 | **proto 不动**：两个塔门 RPC 已带 `tower_id`/`gate_id`，不新增字段、不新增 RPC、不改消息号 | 已确认 |
| schema | **不改** `DataLayer/MySQL/schema.sql`；配置表是内容侧静态配置，不新增 MySQL 表结构 | 已确认 |
| 启动自检 | 配置缺失、同一 `tower_id` 下 `gate_id` 重复、或 `tower_id` 不在塔目录中 → 启动自检报错，不允许带病提供服务 | 已确认 |

**边界**：8004 只回答“这个塔门对这个玩家是否已开启、能否用碎片开启”；塔门配置的内容正确性由内容门禁保证，8004 不反向推断塔结构，也不改 8003 的进度事实。跨塔使用仍返回 `GATE_SHARD_MISMATCH`。

**错误码编号**：`GATE_NOT_OWNED_BY_TOWER = -44`，接在现有最大号 -43 之后；属 8004 道具域，不占管理面 `-38~-43` 区间，也不复用 `GATE_SHARD_MISMATCH(-21)`/`GATE_ALREADY_UNLOCKED(-22)`/`GATE_SHARD_INSUFFICIENT(-23)` 的语义。`UnlockTowerGate` 命中 -44 时必须在任何写操作前返回：**不写 `tower_gate_unlock`、不扣碎片、不记成功流水**。

### 2.7 配置占位与启动告警（D-V2-CFG-01，2026-12-24）

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 占位对象 | `Server/Config/season_config.json`、`Server/Config/skill_variants.json` 当前内容为占位（赛季节奏/任务与变体列表仅用于跑通加载） | 已确认 |
| 回填时点 | **与 D-11（C-01~C-10 内容数值）同批、在 T-8 由策划一次性回填**；不采用“上线前再替换”的路径 | 已确认 |
| 回填前行为 | 8005 Season、8002 SkillSystem 允许启动，但**必须打 warning**：写明占位文件名、占位标识与回填节点 T-8；不得降级为 info，不得静默 | 已确认 |
| 回填后行为 | T-4 门禁要求上述 warning 清零；仍出现 warning 视为配置未完成，不得进入离线产出入库 | 已确认 |
| 契约 | **proto / schema 不动**；只改配置内容与启动日志级别 | 已确认 |

**边界**：warning 只表示“配置是占位、不能作为正式运营依据”，不改变服务可用性，也不阻塞本地联调；正式环境以 T-4 门禁的 warning 清零为准。


---

## 3. V2 八进程边界（目标状态）

| 端口 | 服务 | 核心职责 | 数据所有权 | 主要契约 |
| --- | --- | --- | --- | --- |
| 8001 | CharacterGrowthService | 角色等级、属性、成长 | `player_character` | `character_growth.proto` |
| 8002 | SkillSystemService | 技能体系 + **技能共鸣**（原 8004 职责；共鸣 RPC 待按联机增补 §6.2 以 `skill_system.proto` 扩展回归，`skill_resonance.proto` 已删除） | `player_skills`、`player_proficiency`、`player_resonance` | `skill_system.proto` |
| 8003 | TowerClimbService | 塔目录、进度、队伍/运行编排、**塔前匹配池（`MatchmakingModule`）**、DS 控制面、结算编排、**拉黑名单** | `player_tower_progress`、`tower_run`、`player_blocklist` 等 | `tower_climb.proto`（含 `MatchmakingService` 与拉黑）、`session.proto`（新增，PartyService/RunControlService） |
| 8004 | **ItemService** | 背包/装备、道具实例（塔之石/碎片/消耗品/塔门碎片/**三类材料**）、邮件/流水、掉落快照（含个人掉落）、结算入库 | `item_instance`、`item_ledger`、`item_drop_snapshot`、`item_mail`、`mail_attachment`、`tower_gate_unlock`（新增方案） | `item.proto`（新增） |
| 8005 | SeasonService | 赛季、无限塔开关、主榜/周榜、归档、**赛季材料产出对账** | `season_*`、周榜表、`season_material_grant` | `season.proto` |
| 8006 | **CosmeticService** | Steam 外观库存与市场：外观目录、Steam Inventory 发放/撤销、市场成交对账、退款同步；**不做玩家交易** | `cosmetic_catalog`、`cosmetic_inventory`、`cosmetic_grant`、`market_reconciliation`（新增方案） | `cosmetic.proto`（新增，替代 `trading.proto`） |
| 8007 | SteamService | Steam 登录/好友/Lobby/排行榜同步；**不代提交举报** | `steam_leaderboards` | `steam.proto` |
| 8008 | AntiCheatService | 赛后审计、资格判定、封禁、**举报受理/证据归档/自动冷却判定/申诉**；管理面：**改工单状态、施加处罚（仅运营后台）** | `violation_records`、`player_anti_cheat_status`、`report_ticket`、`report_evidence`、`matchmaking_restriction` | `anti_cheat.proto`（含 `AntiCheatAdminService` 管理面） |

**边界原则**：

- 8003 是 Run 状态与层进度的唯一所有者；8004 是道具实例的唯一写入方；8005 是榜单的唯一写入方；8008 只做审计、资格与举报受理，不写战斗/道具事实，也不写匹配队列。
- 匹配池在 8003 进程内，Redis 权威；8008 只写 `matchmaking_restriction`，8003 只读执行；拉黑名单归 8003。**匹配 4 RPC 属 `MatchmakingService`，与 `TowerClimbService` 同进程同端口 8003**；不新增进程/端口。
- 8006 是 Steam Inventory / MicroTxn / 退款回调的唯一调用方；8007 只管登录、好友、Lobby 与成就，不碰库存，也不代提交举报。
- **不做聊天/公会/语音服务（D-COMM-01）**：不新增聊天进程与聊天 proto；不做世界频道、公会、内置语音与游戏内私聊；沟通只到当前 Run 的队伍文字通道 + 快捷标记与表情；队伍消息不落持久库（Redis 短存 30 分钟用于重连）。
- **8004 与 8006 不互写对方物品**：游戏内道具归 8004（MySQL 权威），外观归 8006（Steam Inventory 权威）；跨域只能由 8003 编排。
- DS 是运行时布局、战斗、掉落的唯一权威；8 个 gRPC 进程不参与实时战斗模拟。
- 客户端只做输入与表现，不本地生成权威布局、不提交权威伤害/掉落/层数，不直连 Steam Inventory 发放接口。

---

## 4. 受影响的契约与数据归属

> 本节只给方案，**不修改契约文件**。唯一例外：8008 管理面（`AntiCheatAdminService`）已按 2026-12-22 决定落到 `Server/Common/proto/anti_cheat.proto`，见 §2.5。

| 契约/数据 | 影响 | 处置 |
| --- | --- | --- |
| `Server/Common/proto/skill_resonance.proto` | 8004 改名后不再由 8004 提供 | 归档；共鸣 RPC 迁入 `skill_system.proto`，旧调用方按版本兼容窗口切换 |
| 新增 `item.proto` | 8004 新契约 | 由联机增补 §6.2 定义；`ItemService` 提供背包/装备/个人掉落快照/结算入库/回滚/邮件/塔门碎片/流水 |
| `item.proto` 掉落表档位规则 | P-14：蓝 300bp、紫 120bp 整石；金/红整石=0 | `LootEntry` 加 `tier`/`whole_stone_rate_bp`/`whole_stone_allowed`/`pity_pool`；快照带 `tier_rules[]`；加法；金红整石为硬拒绝 |
| `tower_climb.proto` 匹配 service | 塔前匹配归 8003 | 新增 `MatchmakingService`（`CreateMatchTicket`/`CancelMatchTicket`/`GetMatchStatus`/`RespondMatchFound`）与 `MatchTicket`；**与 `TowerClimbService` 同进程同端口 8003** |
| `tower_climb.proto` 拉黑 | 8003 持有拉黑名单 | `BlockPlayer`/`UnblockPlayer`/`GetBlocklist`；加法 |
| `anti_cheat.proto` 举报 | 8008 受理、证据、冷却 | `SubmitReport`/`GetReportStatus`/`SubmitAppeal`；`MatchmakingRestriction`；加法 |
| `item.proto` 三类材料 | 独立材料页、赛季材料过期 | `ItemType` 加 3 值；`ItemStack` 加 `container`/`expires_at`/`season_id`；`ConsumeItems`；加枚举/字段/RPC |
| `skill_system.proto` | 增加共鸣相关 RPC/字段 | 加法扩展；旧 `skill_resonance.proto` 调用方在窗口期内由 8002 兼容或网关转发 |
| `tower_climb.proto` | 结算编排需要 8004/8006 | 只加字段/RPC，不改既有语义；`CommitRunDrops` 在 `item.proto`，外观掉落转 8006 |
| `season.proto` | 榜单/周榜 | 加法扩展；不涉及 8004/8006 |
| `anti_cheat.proto` | 道具异常审计 | 复用现有字段；8008 不直连 8004/8006 写数据 |
| `anti_cheat.proto` 管理面 | **已落契约**：`AntiCheatAdminService`（`UpdateReportTicketStatus`/`ApplyPunishment`）+ `ReportTicketStatus`/`PunishmentType` 两个枚举 + 6 个新错误码 | 同进程同端口 8008；token + IP 白名单；仅运营后台；幂等键必填；见 §2.5 |
| 新增 `cosmetic.proto` | 8006 新契约 | 由联机增补 §5.7/§6.2 定义；外观目录/库存/发放/撤销/对账/退款 | **已落契约（fix/contract-inventory）**：7 RPC + `CosmeticState`；8006 实现仍是 `TradingService`，服务端按 M-V2-07/08 切换 |
| `trading.proto` | **已删除（V2 不做玩家交易）** | 文件已从 `Server/Common/proto/` 移除；不设兼容窗口、不保留挂单/成交 RPC 别名 |
| Steamworks Inventory/MicroTxn | 8006 独占接入 | 沙箱与生产隔离；DS、8003、8004、8007 均不得直连库存接口 |
| `DataLayer/MySQL/schema.sql` 的 `player_resonance` | 归属从 8004 改为 8002 | **表结构不变**；只改代码访问方 |
| 塔门配置（按 `tower_id` 分组） | 塔门清单改为配置表驱动，`gate_id` 塔内唯一 | 8004 启动加载并在开门时校验归属；**proto 不动**（§2.6） |
| `Server/Config/season_config.json`、`skill_variants.json` | T-8 前为占位内容 | 8005/8002 启动打 warning；T-8 与 D-11 同批回填，T-4 要求 warning 清零；**proto/schema 不动**（§2.7） |
| `DataLayer/MySQL/schema.sql` item 表 | 仓库当前不存在 | 由联机增补提出新增表方案（含邮件/塔门/外观镜像）；本文不改 schema |

**兼容性口径**：

- 端口不变，客户端按“服务名 + 版本”发现服务；旧客户端若仍调用 `SkillResonanceService`，在兼容窗口内由网关转发到 8002，窗口结束后返回明确弃用错误。
- 8004 不保留 `SkillResonance` 的 RPC 别名，避免“同一端口两套语义”导致审计混乱。
- 8006 不保留 `TradingService` 的挂单/成交 RPC 别名；`trading.proto` 已删除、旧调用方不存在，网关对历史调用直接返回明确弃用错误，避免出现“半交易”语义。
- 回滚只回滚部署镜像与配置，不回滚已写入的 item 数据与已发放外观；道具写入使用 outbox，切换失败时暂停入库。

---

## 5. 迁移顺序（M-V2）

| # | 迁移动作 | 涉及文件 | 前置 | 验收 | 回滚 |
| --- | --- | --- | --- | --- | --- |
| M-V2-01 | 新增 `item.proto` 与 `ItemService` 目标骨架（不接流量） | `Server/Common/proto/item.proto`、`Server/Services/Item/**`、CMake 目标 | 联机增补 §6.2 评审通过 | 可编译、健康检查通过、无调用方 | 移除目标，不影响现网 |
| M-V2-02 | 共鸣职责迁入 8002：`skill_system.proto` 加法扩展；`player_resonance` 访问方改为 8002 | `skill_system.proto`、`Services/SkillSystem/**` | M-V2-01 | 共鸣 RPC 回归通过；8004 不再读写 `player_resonance` | 8002 回退旧版本，8004 旧镜像保留 |
| M-V2-03 | 8004 改名：`service_config.json`、`CommonDef.h`、CMake 目标、部署名从 `SkillResonanceService` 改为 `ItemService`；**端口保持 8004** | 配置/常量/CMake/部署清单 | M-V2-02 | 8004 健康检查为 ItemService；端口未变；服务发现正确 | 回切旧配置与旧镜像 |
| M-V2-04 | 旧 `skill_resonance.proto` 归档；网关兼容转发窗口开启 | proto 归档目录、网关路由 | M-V2-03 | 旧客户端在窗口内可用；新客户端只走新契约 | 恢复旧 proto 与路由 |
| M-V2-05 | 关闭兼容窗口；删除 8004 的旧共鸣路由；完成监控与文档收尾 | 网关、监控、文档 | M-V2-04 + 一个赛季 | 无旧调用；告警无异常 | 保留只读归档，不再回切 |
| M-V2-06 | 8004 契约扩展（加法）：塔之石/碎片/消耗品/塔门碎片、邮件、流水、个人掉落快照；新增 `item_mail`/`mail_attachment`/`tower_gate_unlock` | `item.proto`、`Services/Item/**`、迁移脚本 | M-V2-01、联机增补 §3.8 评审通过 | 绑定与唯一约束生效；邮件 30 天与领取幂等；个人掉落每人独立；旧 RPC 不破 | 关邮件/塔门碎片入口，回全队掉落口径；已写数据保留 |
| M-V2-07 | 新增 `cosmetic.proto` 与 8006 `CosmeticService` 目标骨架（不接流量）；`trading.proto` 冻结（不再新增调用方） | `cosmetic.proto`、`Services/Cosmetic/**`、CMake 目标 | M-V2-06、D-V2-8006 | 可编译、健康检查通过、无调用方；`trading.proto` 无新增引用 | 移除目标，不影响现网 |
| M-V2-08 | 8006 身份切换：配置/常量/CMake/部署名从 `TradingService` 改为 `CosmeticService`；端口保持 8006；Steam Inventory 沙箱联调 | 配置/常量/CMake/部署清单、Steamworks 配置 | M-V2-07 | 8006 健康检查为 CosmeticService；端口未变；沙箱外观发放幂等 | 回切旧配置与 8006=Trading 镜像；外观掉落暂停进 outbox |
| M-V2-09 | **直接删除**旧 `trading.proto` 与 `Server/Services/Trading/`（不设兼容窗口）；外观掉落、市场对账、退款撤销上线；客服口径切换到 Steam 记录 | 网关、监控、运营文档 | M-V2-08 | 无旧交易调用；镜像一致率 100%；退款可追溯；无玩家交易入口 | 停外观掉落与对账；已发放外观保留，不回滚 |
| M-V2-10 | 三类材料：`item_type` 加 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL`；`item_instance` 加 `container`/`season_id`/`expires_at`；`ConsumeItems`；8001 突破、8002 变体、8005 赛季材料 | `item.proto`、8004/8001/8002/8005 | M-V2-06 | 材料页独立；堆叠 999；突破必成；秘典每层 ≤1；赛季材料 20/5 且到期 | 停材料发放；已发放保留 |
| M-V2-11 | 塔前匹配：8003 `MatchmakingModule` + `MatchmakingService` + Redis 队列 + `player_blocklist`/`BlockPlayer` | `tower_climb.proto`、8003 | M-V2-10、M2/M3 | 满员才开；DLC/无限塔不入队；重启可恢复；不降人数 | 关闭匹配，回邀请制；队列只读 |
| M-V2-12 | 举报与冷却：8008 `SubmitReport`/`GetReportStatus`/`SubmitAppeal` + `report_ticket`/`report_evidence`/`matchmaking_restriction`；8003 只读冷却 | `anti_cheat.proto`、8008、8003 | M-V2-11 | 三入口统一；证据取 DS 事件流；仅挂机/掉线自动冷却；7 天申诉 | 停自动冷却，保留人工受理 |
| M-V2-13 | 8008 管理面：`AntiCheatAdminService` 的 token + IP 白名单拦截器、工单状态机、处罚写入（`violation_records`/`matchmaking_restriction`/`player_anti_cheat_status`）、幂等表与审计 | `anti_cheat.proto`（已落）、`Services/AntiCheat/**`、`Server/Config`、`report_ticket` 表 | M-V2-12、运营后台账号与白名单配置就绪 | 非白名单 IP/无 token 调用被拒；非法状态迁移被拒；同 key 重放返回 `replayed=true`；处罚写库后 8003 冷却立即生效 | 关管理面端口路由，回退为纯人工 SQL 处置；已写工单/处罚保留 |

**顺序理由**：

1. 先有新契约与骨架，再迁职责，最后改身份，避免 8004/8006 在同一时刻既换语义又换实现；
2. 共鸣先并入 8002，8004 才能空出为道具域；
3. 端口不变降低客户端与服务发现风险；
4. 旧契约保留一个兼容窗口，避免旧客户端直接断服；
5. **先道具后外观**：8004 的绑定/邮件/个人掉落先稳定，8006 再接入 Steam Inventory，避免经济系统同时变更导致资损无法归因。

---

## 6. 与两份增补的引用关系

| 文档 | 引用点 | 本文对应 |
| --- | --- | --- |
| 《概要设计增补：4 人联机爬塔与赛季无限塔层》 | A-02/A-03/A-09/A-10、C-16、M3、§3.8、§5.2、§5.7、§6.2 `item.proto`/`cosmetic.proto` | D-V2-8004、D-V2-8006、§2、§4、§5 |
| 《概要设计增补：地图生成模块与工程质量体系接入》 | §1.4 服务边界、§1.6 掉落入库、C-16 | D-V2-8004、D-V2-8006、§2、§3 |
| 《ItemService 8004 契约核对清单》 | §2 RPC 清单、§3 消息与绑定/唯一性、§5 下一步 | D-V2-8004、§2.1、§4、§5 |
| 《AntiCheatService 8008 契约核对清单》 | 管理面 RPC/枚举/错误码、调用方限制、状态流转、幂等、验收 | D-ADMIN-8008-01、§2.5 |

两份增补中的 8004/8006 身份描述以本文为准；若出现“待拍板/建议”措辞，视为已由 D-V2-8004、D-V2-8006 关闭。

---

## 7. 风险与待办

| # | 风险/待办 | 响应 |
| --- | --- | --- |
| V2-R01 | 配置/常量/CMake 改名遗漏，导致 8004 仍起旧服务 | M-V2-03 用启动自检校验服务名与端口；部署清单 Review |
| V2-R02 | 旧客户端仍调用 `SkillResonanceService` | M-V2-04 兼容窗口 + 网关转发；监控旧调用量 |
| V2-R03 | 共鸣迁入 8002 后与技能事务边界不清 | 共鸣只读技能标签/熟练度；写操作仍由 8002 单事务处理 |
| V2-R04 | 8004 道具表尚未落 schema | 联机增补先给新增表方案；落码前完成评审，不在本文改 schema |
| V2-R05 | 回滚时 item 数据与旧服务语义冲突 | 道具写入 outbox；切换失败暂停入库，保留事件 |
| V2-R06 | 8006 改名/换语义遗漏，导致 8006 仍起 TradingService 或同时暴露两套语义 | M-V2-08 启动自检校验服务名与端口；`trading.proto` 冻结新增引用；部署清单 Review |
| V2-R07 | Steam Inventory 回调丢失/重复，外观发放与本地镜像不一致 | 幂等键 + outbox 重试；定时对账 + 差异告警；以 Steam 为准 |
| V2-R08 | 退款撤销与已装备/已消耗外观冲突，误删玩家资产 | 已装备/已消耗只置 `REVOKED` 不回滚表现；未发货直接取消；建立客服口径 |
| V2-R09 | itemdef 可交易/可市场价格配置误配，导致本应绑定外观进入市场 | itemdef 配置走发布评审；运行期禁止修改可交易性；上线前用沙箱清单核对 |
| V2-R10 | Steam Community Market 无逐笔游戏侧事件，客服无法解释外观归属 | 对外口径以 Steam 记录为准；`market_reconciliation` 保留窗口差异；不承诺实时 |
| V2-R11 | 8004 邮件/塔门碎片新增表未落 schema，迁移顺序被打乱 | M-V2-06 与 M2 同批评审；只增不改；回滚保留数据 |
| V2-R12 | 8004 与 8006 职责渗透（互写对方物品）导致资损 | 调用矩阵显式禁止；代码评审 + MP-12 门禁；跨域只经 8003 |
| V2-R13 | P-14 掉落表配置/热更错误，导致金/红出整石或整石/碎片保底串池 | 快照发布期静态校验 + 8004 结算期拒绝（`WHOLE_STONE_FORBIDDEN`）；`tier_rule_version` 随快照冻结；MP-12 阻断；见联机增补 §3.8.3 |
| V2-R14 | 匹配池放 8003 后随会话流量放大，或 Redis 队列重启丢失/重复出队 | Redis 权威 + Lua 原子摘取 + ticket 幂等 + cleaner；按拆分触发条件评估 8009；见联机增补 §2.3.1 |
| V2-R15 | 8008 举报与 8003 拉黑/冷却职责渗透，出现越权封禁或绕过冷却 | 8008 只写 `matchmaking_restriction`，8003 只读执行；`player_blocklist` 归 8003；调用矩阵与代码评审；见 §2.4 |
| V2-R16 | 三类材料过期/突破扣减跨服务不一致（8001 与 8004 双写） | 规则在 8001、扣减在 8004 `ConsumeItems`；幂等键 + 失败回滚；赛季材料过期审计；见联机增补 §3.8.7 |
| V2-R17 | 8008 管理面被越权调用（token 泄露、白名单误加、网关透传 admin 头），导致任意封禁或改工单 | token 与 IP 双条件、独立 interceptor、token 不入消息体不进日志；白名单变更走双人审批；管理面与对外 service 分端口路由/分网段；调用方审计与告警；见 §2.5 |
| V2-R18 | 塔门配置漏项/`gate_id` 重复/`tower_id` 不在塔目录，导致塔门错配或跨塔开启 | 8004 解锁按 `tower_id` 查配置，不匹配返回 `GATE_NOT_OWNED_BY_TOWER(-44)` 且不落库不扣碎片；8003 `IsGateOpen`/`SeedGate` 按 `tower_id` 解析、删除写死 `gate_id=1`，配置缺失 fail-closed；启动自检阻断；见 §2.6 |
| V2-R19 | `season_config.json` / `skill_variants.json` 占位被误当正式配置发布，赛季节奏与变体解锁失真 | 启动必须打 warning 并带 T-8 回填标识；T-4 门禁要求 warning 清零；D-11 同批回填；见 §2.7 |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：V2 八进程边界、端口、数据所有权、契约归属 | 架构 |
| v1.1 | 2026-12-21 | **已确认 D-V2-8004**：8004 改名 ItemService，共鸣并入 8002，端口不变；新增受影响契约、迁移 M-V2-01–05、兼容与回滚、风险 | 架构 |
| v1.2 | 2026-12-21 | **已确认 D-V2-8006**：8006 改为 CosmeticService（Steam 外观库存与市场），不做玩家交易，端口不变；新增 §2.2、8004 覆盖范围补充、`cosmetic.proto`、M-V2-06–09、V2-R06–R12；同步 §3/§4/§6 引用。只提方案，不改 proto/schema | 架构 |
| v1.3 | 2026-12-21 | 对齐 **P-14**（道具与经济 14 项定稿）：蓝整石 3%、紫 1.2%，金/红只出碎片、无整石掉落路径；整石保底仅蓝/紫，金/红走碎片保底。更新 §2.1 8004 覆盖范围、新增 V2-R13。只提方案，不改 proto/schema | 架构 |
| v1.4 | 2026-12-21 | 三处边界裁定：**D-MM-01** 匹配池归 8003 内 `MatchmakingModule`、Redis 权威；**D-V2-8008-01** 8008 受理举报/证据/冷却判定、8003 执行拉黑与冷却；**D-V2-8004** 扩展三类材料与独立材料页。新增 §2.3/§2.4、M-V2-10–12、V2-R14–R16；更新 §3/§4。只提方案，不改 proto/schema | 架构 |
| v1.5 | 2026-12-21 | 新增 **D-COMM-01**：不做世界频道、不做公会、语音不内置、私聊交给 Steam，不新增聊天/公会/语音服务与 proto；§3 边界原则补一条。同步作废《概要设计（完整版）》§3.8.1/§3.9.5 与《技能体系模块（优化）详细设计文档》§290/§295 的旧口径 | 架构 |
| v1.6 | 2026-12-22 | 新增 **D-ADMIN-8008-01**（§2.5）：8008 运营后台管理面 `AntiCheatAdminService`，只有 `UpdateReportTicketStatus`/`ApplyPunishment`；调用方限运营后台，鉴权为 `x-admin-token` + IP 白名单；写明工单状态流转、处罚生效面、幂等。**管理面六个错误码定在 -38~-43**（现有实现已用到 -37，-14/-15 已被 `VERSION_CONFLICT`/`ITEMS_INSUFFICIENT` 占用，故不插空复用）。契约已落 `anti_cheat.proto`；同步 §3/§4/§5（M-V2-13）/§6/§7（V2-R17） | 架构 |
| v1.7 | 2026-12-22 | 契约清账（fix/contract-inventory）：`cosmetic.proto` 已补（7 RPC + `CosmeticState`），`skill_resonance.proto` 已删除且 8002 不再注册 `SkillResonanceService`；基线份数由“8 份契约”改为**9 份**（新增 cosmetic、删除 skill_resonance）。§2.2 现状表、§3 8002 行、§4 契约表同步 | 架构 |
| v1.8 | 2026-12-24 | **交易能力下线落文**：§0 基线由 9 份契约改回 **8 份**（`anti_cheat / character_growth / cosmetic / item / season / skill_system / steam / tower_climb`），`trading.proto` 与 `Server/Services/Trading/` 已删除；§3 退役说明保持“V2 不做玩家交易”口径，不写“待实现” | 架构 |
| v1.9 | 2026-12-24 | 登记两条工程取舍：**§2.6 D-V2-GATE-01** 塔门按 `tower_id` 映射、配置表驱动、8004 校验门归属该塔、proto/schema 不动；**§2.7 D-V2-CFG-01** `season_config.json`/`skill_variants.json` 占位与 D-11 同批在 T-8 回填，其间 8005/8002 启动打 warning、T-4 要求清零。同步 §4 契约表与 V2-R18/R19 | 架构 |
| v1.10 | 2026-12-24 | §2.6 补落地口径：新增 **`GATE_NOT_OWNED_BY_TOWER(-44)`**（8004 解锁时 `gate_id` 与 `tower_id` 映射不一致或该塔未收录，不落库、不扣碎片）；8003 `IsGateOpen`/`SeedGate` 按 `tower_id` 解析、删除写死 `gate_id=1`、配置缺失 fail-closed；同步 V2-R18 | 架构 |
