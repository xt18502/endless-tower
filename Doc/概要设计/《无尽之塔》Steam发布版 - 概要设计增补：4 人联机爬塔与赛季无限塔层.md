# 《无尽之塔》Steam发布版 - 概要设计增补：4 人联机爬塔与赛季无限塔层

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.18 |
| 日期 | 2026-12-22 |
| 状态 | 待评审 |
| 文档类型 | 概要设计增补（架构决策 + 服务边界 + 契约变更方案） |
| 基线 | V2 服务边界：8 个业务进程（8001–8008）、`Server/Common/proto` 8 份契约（`trading.proto` 已下线）、`Server/Config/service_config.json`、`DataLayer/MySQL/schema.sql`、UE5.3 客户端 |
| 关联基线 | 《V2 服务边界文档》v1.2：**D-V2-8004 已确认**（8004 = ItemService，共鸣并入 8002，端口不变；迁移 M-V2-01–05）；**D-V2-8006 已确认**（8006 = CosmeticService，Steam 外观库存与市场，不做玩家交易；迁移 M-V2-06–09） |
| 权威模型 | **DS 是运行时布局、战斗、掉落的唯一权威；客户端只做输入与表现；Python core 只做离线生产与校验**（v1.1 决策，见 §3） |
| 无限塔生成 | **普通模式 per-run 种子链（含 `run_id`），同队一致；每周 ranked 模式全服同周同图（`ranked_seed`）；DS 从预烘焙模块库拼装；无限塔不按层预烘焙；固定塔仍全量预烘焙**（v1.3 决策，见 §4.2） |
| 排名口径 | **赛季主榜（归一化有效层数，不按种子分组）+ 每周 ranked 巅峰榜；`run_seed`/`ranked_seed` 不进入分榜键**（v1.3 决策；D-15/D-16 已确认）；**首期只对赛季无限塔开榜（D-03）、组队榜只收预组队（D-02），见 §1.3** |
| 上游需求 | 32 座固定层数塔（主线 6/8/10/12 层）；DLC 增加塔与层数；赛季新增塔/支线；每赛季开放无限塔层并按难度与到达层数排名；支持单人及最多 4 人联机爬塔 |
| 关联增补 | `origin/doc/mapgen-integration` 分支的《概要设计增补：地图生成模块与工程质量体系接入》（下称“地图生成增补”；已按本决策同步修订为 v1.3，本地 `main` 尚未合入） |
| 约束 | 本增补**只提方案**：不修改 `Server/Common/proto/*.proto`、不修改 `DataLayer/MySQL/schema.sql`、不改既有 Doc 正文、不改客户端 `TargetPlatforms` |

---

## 0. 增补说明

### 0.1 目的与覆盖范围

本文回答五个问题，并为每个问题给出可评审的结论，而不是只列选项：

1. 联机会话、队伍、匹配、进场、断线重连分别归哪个进程，是否新增 Party/Session 服务或第 9 个进程；
2. 战斗与掉落的权威模型如何在客户端、服务端、Dedicated Server（DS）之间划分，以及与 AntiCheat 8008 的关系；
3. 赛季无限塔层的生成、难度曲线、种子、层记录与排行榜如何设计，单人/组队口径如何分开；
4. proto 与 schema 需要哪些变更、按什么顺序迁移；
5. 与 TowerClimb 8003、ItemService 8004 的接口关系与数据所有权。

覆盖范围是**架构与服务契约层面**。具体战斗数值、技能平衡、关卡美术规范不在本文范围。

### 0.2 与既有文档及分支的关系

- 既有两份概要设计（可落地版 / 完整版）的玩法章节是需求基线，本文不修改其正文，只做增量增补。
- `origin/doc/mapgen-integration` 已给出地图生成模块的三层边界、manifest 契约、种子公式与冲突清单。本文已读取该分支并**继承其种子公式与 manifest 契约**，但对其“运行时由客户端 Python core 生成布局”的前提做修订，原因见 §4.3。
- 本文与地图生成增补的差异、被解决的旧冲突、新增冲突，统一登记在 §4.3 与 §8。

### 0.3 基线、假设与命名冲突

| # | 事项 | 本文采用的口径 | 说明 |
| --- | --- | --- | --- |
| A-01 | 业务进程数量 | **8 个，不新增第 9 个业务进程** | 端口 8001–8008 不变 |
| A-02 | 8004 的身份 | **ItemService（道具/背包/掉落）** | **已确认（D-V2-8004，2026-12-21）**：端口 8004 不变；仓库现状仍为 `SkillResonanceService`，按 V2 服务边界文档 M-V2-03 改名 |
| A-03 | 技能共鸣的归属 | 合并进 8002 SkillSystemService | **已确认（D-V2-8004，2026-12-21）**：共鸣依赖技能标签与熟练度，与技能域同生命周期；`player_resonance` 表结构不变，访问方改为 8002 |
| A-04 | 平台 | 客户端 **Win64**；DS 首期 **Win64**（**D-09 已确认**：首发只承诺 Win64 DS，Linux DS 第二阶段） | 与 `.uproject` 的 `TargetPlatforms: Windows` 和 Build.cs 的 Win64 Steam SDK 硬编码一致；Linux/SteamOS 不在本里程碑承诺 |
| A-05 | 接入层 | 业务进程之外可以有 Gateway/BFF | 客户端不应长期直连 8001–8008；网关是否单列由既有网关任务决定，**不计入 8 个业务进程**，也不属于本次 Party/Session 决策 |
| A-06 | 数据层 | MySQL 8.0 + Redis 6.0 为强依赖；TcaplusDB 为可选 | TcaplusDB 客户端当前缺失，V2.1 的遥测/审计先落 MySQL/Redis，接口保留异步落 Tcaplus 的扩展点 |
| A-07 | 周榜 ranked seed 数量与公示 | **每座赛季无限塔每周 1 个 `ranked_seed`**；对外公示种子公式、周标识与版本输入，**不公示布局惩罚权重** | **已确认（D-15）**：全服同周同图；布局惩罚权重仅在服务端/内容侧配置 |
| A-08 | 归一化的影响范围 | **只影响排序与展示**；`floor_reached`、结算档位、掉落、成就全部按原始值 | **已确认（D-16）**：`effective_floor` 不得用于结算档位判定 |
| A-09 | 8006 的身份 | **`CosmeticService`：Steam 外观库存与市场；不做玩家间交易** | **已确认（D-V2-8006，2026-12-21）**：端口 8006 不变；`trading.proto` 退役，新增 `cosmetic.proto`；外观归 Steam Inventory，游戏内道具归 8004 |
| A-10 | 道具绑定口径 | 塔之石、塔之石碎片、消耗品、塔门碎片**全部绑定**；外观可交易性由 Steam itemdef 决定 | 已定（§3.8.2）；绑定由 8004 入库事务写入，无解绑接口 |
| A-11 | 塔之石掉率与保底口径 | **P-14（道具与经济 14 项已定）**：蓝整石 3%、紫 1.2%；**金/红只出碎片、无整石掉落路径**；整石保底只作用于蓝/紫，金/红走碎片保底 | 已定（§3.8.3）；数值随掉落快照冻结，8004 不写死概率 |
| A-12 | 塔前匹配归属 | **队列在 8003 进程内（`MatchmakingModule`），Redis 权威；不新增第 9 个进程**；DLC/无限塔不入队 | 已定（§2.3.1，D-MM-01） |
| A-13 | 举报职责 | **8008 受理+证据+自动判定；8003 执行拉黑与冷却；Steam 举报由客户端唤起，不代提交** | 已定（§5.8） |
| A-14 | 三类材料 | 塔之心核/技能秘典/赛季材料为**独立材料页**，不占消耗品/仓库格；全绑定、金币买不到、不回收、不交易 | 已定（§3.8.7） |
| A-15 | 沟通口径 | **不做世界频道、不做公会、语音不内置**；沟通只到队伍通道 + 快捷标记与表情；匹配在塔前 | 已定（§2.3.2，D-COMM-01）；完整版 §3.8.1 已按此改写 |

> **已确认**：A-02/A-03 由 D-V2-8004 关闭，详见《V2 服务边界文档》§2/§5。8004 改名不改端口；共鸣并入 8002；迁移按 M-V2-01–M-V2-05 执行。
>
> **已确认（D-15/D-16）**：每座赛季无限塔每周只发布 1 个 `ranked_seed`，公示种子公式与周标识，不公示布局惩罚权重；归一化只影响排序与展示，结算档位按原始层数。8005 的周榜轮换与结算口径以 §4.6/§4.7 为准。

### 0.4 术语

| 术语 | 含义 |
| --- | --- |
| 塔（Tower） | 内容单元。一座塔有固定或无限的层集合，拥有独立解锁链、主题与进度 |
| 层（Floor） | 进度单元。有限塔的层号为 1..N；无限塔层号无上限 |
| 支线（Branch） | 挂在某一主层上的可选层，拥有独立 `branch_id`，不改变主层进度 |
| 运行（Run） | 一次爬塔会话，是联机、结算、掉落、排名的原子单位，`run_id` 全局唯一 |
| 队伍（Party） | 赛前大厅内的 1–4 人组织，`party_id` 标识；运行开始后以 `run_member` 快照为准 |
| DS | UE5 Dedicated Server，承载实时战斗仿真，不属于 8 个 gRPC 业务进程 |
| Tier | 难度档：NORMAL / HARD / NIGHTMARE，创建运行时选定，排名按档分开 |
| 本地权威（已废止） | v1.0 曾用于单人非排名；v1.1 起取消，所有模式统一 DS 权威，客户端不存在权威分支 |
| 预烘焙 | 离线用地图生成管线产出层 manifest 与资产，运行时只加载/拼装，不做几何合成 |

### 0.5 明确不做

| # | 不做 | 原因 |
| --- | --- | --- |
| N-1 | 不做 5 人及以上、PvP、跨队混战 | 需求上限 4 人；PvP 会改变权威与匹配模型 |
| N-2 | 不做运行中换人、中途加入、观战 | 破坏排行榜口径与结算一致性 |
| N-3 | 不做主机迁移（Host Migration） | 统一用 DS，避免客户端主机权威带来的作弊面 |
| N-4 | 不做跨人数匹配（2 人队排进 4 人局） | 组队榜按人数分榜，混排会使难度不可比 |
| N-5 | 不做 Linux 客户端与 Linux DS 的首期交付 | 见 §7.2 平台结论 |
| N-6 | 不在 DS 运行时跑扩散模型或 Python 几何合成 | 见 §4.3；运行时只做确定性拼装/加载 |
| N-7 | 不修改既有 proto/schema 文件 | 本文只给变更清单与顺序 |

---

## 1. 需求到架构的映射

### 1.1 内容模型：塔、层、支线、赛季

把“32 座塔 / 固定层数 / DLC 扩展 / 赛季新增塔与支线”统一成四层内容模型，避免把塔写进代码：

| 对象 | 关键字段 | 归属 | 变更方式 |
| --- | --- | --- | --- |
| 塔定义 | `tower_id`、`kind`（MAIN/DLC/SEASON）、`floor_count`、`boss_floor`、`elite_interval`、`theme_id`、`content_version`、`unlock_tower_id`、`required_base_level`、`status` | 8003 TowerClimb（内容目录） | 配置/内容包热更，不发版 |
| 层定义 | `tower_id`、`floor_index`、`floor_kind`（NORMAL/ELITE/BOSS/BRANCH/SHOP/MECHANISM）、`branch_id`、难度参数引用、`manifest_ref` | 8003 + 内容包 | 固定塔预烘焙 manifest 随内容包更新；无限塔无按层 manifest |
| 支线 | `tower_id`、`branch_id`、`parent_floor`、`kind`、`depth_ratio`、`area_scale`、`unlock_condition` | 8003（目录）+ manifest（几何） | 赛季/DLC 增量 |
| 赛季绑定 | `season_id`、`tower_id`、`mode`（FINITE/INFINITE）、`tier_mask`、`start_time`、`end_time`、`module_pool_version`、`difficulty_normalization_table_version` | 8005 Season | 每赛季配置 |

**结论**：

- 32 座塔是**数据行**，不是 32 个代码分支；首发 32 座以主线塔为主，主线塔的 `floor_count ∈ {6,8,10,12}`，后续 DLC 再新增塔与层数。
- DLC 支持两种扩展：新增塔行；或在既有塔尾部追加层（`floor_count` 增大，已通关层与 `highest_floor` 保持有效）。
- 赛季可以新增有限塔（赛季主题 6/8/10/12 层）或无限塔；赛季塔通过 `season_tower` 绑定，赛季结束自动关闭，不删除数据。
- 支线的进度不写入主层 `highest_floor`；支线只产出一次性奖励与图鉴/成就，不参与无限塔排名。
- `tower.kind` 与 `floor_count` 的组合决定玩法：`MAIN/DLC + 有限层` = 固定塔；`SEASON + 有限层` = 赛季有限塔；`SEASON + 无限` = 赛季无限塔（`floor_count = 0` 表示无上限）。

### 1.2 会话模型：队伍、运行、成员

| 对象 | 生命周期 | 关键约束 |
| --- | --- | --- |
| Party | 创建 → 邀请/加入 → 准备 → 开始运行 → 运行中保持 → 解散 | 1–4 人；同一玩家同时只能在一个 Party；队长可转移；运行开始后不允许换人 |
| Run | 创建 → 分配 DS → 加载 → 进行中 → 结算 → 关闭/失败/中止 | 一个 Party 同时只能有一个活跃 Run；一个玩家同时只能在一个活跃 Run；`run_id` 由服务端生成 |
| RunMember | 加入 → 已连接 → 掉线 → 重连/离开 → 结算 | 掉线有宽限期；宽限期内保留角色与掉落归属；超时按“离开”处理 |
| FloorCheckpoint | 每层通关写一次 | 用于 DS 崩溃/全员掉线后的进度恢复与结算依据 |

标识约定：`run_id`/`party_id` 采用 **UUIDv7**（16 字节、时间有序），proto 用 36 字符 string，MySQL 用 `BINARY(16)`；`run_seed` 为 64 位无符号整数，只由服务端派生。

### 1.3 排名模型：赛季、模式、人数、难度

排名口径由“主榜 + 周榜”两套确定：

```
主榜 key   = season_id + tower_id + mode + party_size + difficulty_tier
周榜 key   = season_id + ranked_week + tower_id + mode + party_size + difficulty_tier
mode       = SOLO | COOP | RANKED_WEEKLY
party_size = 1 | 2 | 3 | 4
tier       = NORMAL | HARD | NIGHTMARE
```

- **主榜**：收录该赛季该塔所有无限塔 Run，不按种子分组；用 D 方案 `effective_floor` 排序。
- **周榜**：每周固定 `ranked_seed`，全服同周同图；只收录 `RANKED_WEEKLY` 且匹配本周种子的 Run，取每人/每队最好成绩。
- **单人/组队分开**：`SOLO` 只接受 `party_size=1`；`COOP` 接受 2–4 人，且再按人数分榜。
- **难度分开**：同一层在 HARD/NIGHTMARE 下的怪物强度不同，不能合并排名；每个 tier 独立榜。
- **排序**：`effective_floor` 降序；同有效层数按 `normalized_elapsed_ms` 升序；再同则按 `achieved_at` 升序。
- **记录内容**：`floor_reached`、`effective_floor`、`elapsed_ms`、`normalized_elapsed_ms`、`tier`、`party_size`、`layout_difficulty_index`、`roster_snapshot`、`run_id`、`ranked_week`、`content_version`、`achieved_at`、`eligibility`。
- `run_seed`/`ranked_seed` 只用于复现、审计与周榜校验，不进入任何分榜键。
- **首期只对赛季无限塔开榜（D-03 已确认，2026-12-23）**：主线塔、DLC 塔、赛季有限塔**不设速通榜**；它们的通关时间只写个人档案/成就与运营统计，不进公共榜、不发排名奖励。榜单只有赛季无限塔的主榜与周榜。
- **组队榜只收预组队（D-02 已确认，2026-12-23）**：`COOP` 榜只接受塔前组好的队伍（`party_origin=PRE_MADE`，邀请/好友）；匹配组建的队伍（`party_origin=MATCHED`）只能打非排名 Run，结算一律不上榜。8003 需在 Party/Run 上记录该来源（契约增量：`tower_climb.proto` 加字段），8005 写榜前校验。
- **分榜数固定**：每座无限塔 4 个人数档（1/2/3/4）× 3 个难度档 = **12 个主榜**，加每周 **12 个周榜**；不因补位或速通另开榜。

### 1.4 关键不变量

| # | 不变量 | 违反后果 |
| --- | --- | --- |
| I-1 | 客户端永远不能提交 `run_id`、`seed`、`floor_reached`、伤害或掉落结果作为权威值 | 可伪造排名与道具 |
| I-2 | 一个 `run_id` 的结算最多生效一次（幂等） | 重复发奖/重复上榜 |
| I-3 | 排名只接受 `authority=DS` 且 `result_sig` 校验通过的结果 | 本地修改可上榜 |
| I-4 | 同一层在 1/2/3/4 人、三个 tier 下几何一致，只有数值与机制密度不同 | 排名不可比、预烘焙失效 |
| I-5 | 每个 `(steam_id, tower_id)` 独立进度；赛季无限塔进度按赛季隔离 | 32 座塔互相覆盖、赛季串档 |
| I-6 | 道具实例只能由 8004 写入；运行/进度只能由 8003 写入；榜单只能由 8005 写入 | 双写冲突、无法审计 |

---

## 2. 进程归属与服务边界（问题 1）

### 2.1 总体分层

```mermaid
flowchart TB
    subgraph Client["客户端（Win64，UE5.3）"]
        UI["UMG / 大厅 / 结算"]
        ND["UE Net Driver（UDP）"]
        MG["本地地图装配（只读 manifest）"]
    end

    subgraph Access["接入层（非 8 业务进程）"]
        GW["Gateway / BFF（既有网关任务）"]
    end

    subgraph Biz["8 个业务进程（gRPC，8001–8008）"]
        CG["8001 CharacterGrowth"]
        SK["8002 SkillSystem（含共鸣）"]
        TC["8003 TowerClimb<br/>塔目录 / 进度 / Party / Session / Run"]
        IT["8004 ItemService<br/>背包 / 掉落 / 结算入库"]
        SE["8005 Season<br/>赛季 / 榜单 / 归档"]
        TR["8006 Cosmetic<br/>外观库存 / Steam 市场"]
        ST["8007 Steam"]
        AC["8008 AntiCheat"]
    end

    subgraph RT["实时层（非业务进程）"]
        DS["UE5 Dedicated Server<br/>权威战斗 / AI / 掉落判定"]
        AL["DS Fleet Allocator<br/>Agones / 云游戏服务器 API"]
    end

    subgraph Data["数据层"]
        MY["MySQL 8.0"]
        RD["Redis 6.0"]
        TP["TcaplusDB（可选）"]
    end

    UI --> GW
    GW --> TC & IT & SE & ST & CG & SK & TR
    ND -->|"Join Ticket"| DS
    DS -->|"RunControl（mTLS）"| TC
    DS -->|"SkillConfig / CombatRules（mTLS，只读）"| SK
    DS -->|"LootSnapshot（只读）"| IT
    DS -->|"遥测（异步）"| AC
    TC --> AL
    TC --> IT & SE & AC & CG & SK
    SE --> AC & ST
    IT --> MY & RD
    TC --> MY & RD
    SE --> MY & RD & TP
```

### 2.2 决策 D-1：不新增第 9 个业务进程，Party/Session 归入 8003

**结论**：V2.1 不新增 PartyService/SessionService 进程；队伍、匹配、运行生命周期、DS 分配编排、断线重连全部作为 8003 TowerClimb 的内部模块实现，对外通过新增的 `PartyService` 与 `RunControlService` 两个 gRPC service 暴露（可以同进程不同端口/不同 mTLS 策略）。

理由：

| # | 理由 | 说明 |
| --- | --- | --- |
| R-1 | 运行生命周期与爬塔进度是同一个状态机 | “开始运行 / 进入下一层 / 通关检查点 / 结算 / 中止”与 `player_tower_progress` 强耦合，拆进程会引入跨服务事务与补偿 |
| R-2 | 会话操作不是实时热路径 | 战斗在 DS；8003 只承担 StartRun/ResumeRun/Heartbeat 等低频调用，不构成性能瓶颈 |
| R-3 | Steam Lobby 不能做权威 | Steam Lobby 由客户端创建和维护，房主可篡改队伍信息；排名队伍必须服务端权威 |
| R-4 | 当前首要矛盾是“8 进程尚不可构建” | 新增第 9 进程会同时增加 CMake、端口、配置、部署、监控、契约六份成本，收益不足 |
| R-5 | 后续可无痛拆分 | `PartyService`/`RunControlService` 的 proto 与实现解耦；拆分时把模块搬到 8009，8003 只保留 `run_id` 引用，属绞杀者模式 |

**拆分触发条件**（满足任两条再评估 8009）：

- 同时活跃 Run 持续 > 5 万，或会话类 RPC 峰值 > 5k QPS；
- 会话可用性 SLO 要求高于塔内容服务（例如 99.95% vs 99.9%），需要独立发布窗口；
- 出现第二种玩法（PvP、开放世界组队）复用 Party；
- 8003 的发布节奏被塔内容/赛季配置阻塞，无法独立扩容。

**为什么不是其他进程**：

- 8007 SteamService：只做 Steam 登录、Lobby 社交邀请、成就/云存档/Steam 榜同步，不持有队伍权威状态；
- 8005 SeasonService：只做赛季日历、赛季塔启用、榜单与归档，不持有运行状态；
- 8001/8002/8004/8006：与队伍/运行无关。

### 2.3 职责矩阵

| 能力 | 归属 | 说明 |
| --- | --- | --- |
| 创建/解散队伍、邀请、加入、踢人、转移队长 | 8003 PartyService | 队伍状态写 Redis（热）+ MySQL（持久化） |
| Steam 好友邀请/大厅展示 | 8007 + 客户端 Steamworks | 只做社交通道，不参与权威判定 |
| 准备检查（等级、封禁、赛季开启、塔解锁、无活跃 Run） | 8003 | 调用 8001/8005/8008 做只读校验 |
| 塔前匹配（固定塔/赛季有限塔） | 8003 MatchmakingModule | Redis 权威队列；满员才开；DLC 塔与无限塔不入队；**匹配产出队伍标 `party_origin=MATCHED`，不得进入任何榜（D-02）**；见 §2.3.1 |
| 举报受理与证据归档 | 8008 | 三个入口统一受理；证据取 DS 事件流/战斗日志；见 §5.8 |
| 创建 Run、选塔/模式/难度档 | 8003 | 服务端生成 `run_id`，客户端不得指定 |
| DS 分配 | 8003 `AllocationPort` → Agones/云 API | 开发环境用静态池；生产用 Agones `GameServerAllocation` |
| DS 注册/心跳/容量上报 | 8003 RunControlService | DS 每 5s 心跳，3 次丢失判 unhealthy |
| 进场票据 | 8003 签发，DS 本地校验 | HMAC-SHA256，60s 有效，绑定 `run_id + steam_id + roster_hash` |
| 战斗仿真/伤害/AI/掉落判定 | DS | 见 §3 |
| 战斗运行时状态（体力/法力/冷却/共鸣/羁绊/组合技窗口） | DS | 见 §3.7；8002 只提供配置与结算公式 |
| 技能/共鸣/组合技配置与结算 | 8002 SkillSystemService | 配置版本化、公式与赛后校验；DS 用签名配置快照执行 |
| 层通关检查点 | DS → 8003 | 每层一次，含签名摘要 |
| 运行结算 | 8003 编排，8004 入库，8005 上榜 | 见 §3.5；**只有赛季无限塔且 `party_origin=PRE_MADE` 的 Run 才提交上榜**（D-02/D-03） |
| 断线重连 | 8003 签发新票据，DS 保留角色 | 见 §2.6 |
| 赛季无限塔开关/冻结/归档 | 8005 | 8003 每次 StartRun 校验赛季状态 |
| 排行榜写入/查询 | 8005 | 只接受 8003 提交的已校验结果；**只处理赛季无限塔榜，主线/DLC/有限塔无榜可写（D-03）**；拒绝 `party_origin=MATCHED`（D-02） |
| 反作弊资格 | 8008 | 只读判定 + 异步审计，不进战斗热路径 |

#### 2.3.1 塔前匹配：归属、存储与恢复（D-MM-01）

**已定行为**：匹配发生在塔前界面（选塔 → 选人数 → 匹配），**不设全局大厅**；1–4 人自选、**满员才开**、目标 1 人直接单人进；校验塔门已开、发起者可挑战上界 ≥ 起始层、赛季塔已开放，**不校验队员上界**；超时三选一、**不自动降人数**。

| 裁定项 | 结论 | 理由 |
| --- | --- | --- |
| 队列归属 | **8003 TowerClimb 进程内的 `MatchmakingModule`**，对外暴露 `MatchmakingService` gRPC（同进程、复用 8003 端口与 mTLS；如需独立鉴权可同进程另开端口） | 不新增第 9 个业务进程；匹配与 Party/Run 是同一状态机，拆出去要跨服务事务 |
| 队列状态 | **Redis 为权威**；进程内存只做本地索引/去抖缓存，可随时丢弃重建 | 多实例部署、滚动重启、超时清理都需要共享状态；内存队列会丢单/重复出队 |
| 与 DS 分配衔接 | 匹配成功 → 原子摘队 → 创建 Run(`CREATED`) → `Allocate`（30s 超时）→ 成功发 JoinTicket；失败按退避回队首 | 复用 §2.5 进场时序，不在匹配层直连 DS |
| 重启恢复 | Redis AOF/RDB + 条目 `lease_expires_at` 心跳续租；启动扫描 rehydrate；cleaner 每 5s 摘除过期条目并通知客户端重排 | 进程无状态化，滚动重启不丢队列；客户端看到“匹配已失效”而不是静默卡死 |

**队列键与元素**：

| Key | 类型 | 内容 | TTL |
| --- | --- | --- | --- |
| `mm:queue:{mode}:{tower_id}:{party_size}:{tier}` | ZSET | score=`enqueued_at`，member=`match_ticket_id` | 无（cleaner 摘除） |
| `mm:ticket:{match_ticket_id}` | HASH | `party_id`、`leader_steam_id`、`roster_hash`、`start_floor`、`checks`、`state`、`lease_expires_at`、`retry_count` | 10min 滚动续租 |
| `mm:lock:{mode}:{tower_id}:{party_size}:{tier}` | String | 出队互斥锁（Lua 原子摘取） | 5s |
| `mm:party:{party_id}` | String | 防同一队伍重复入队 | 与 ticket 一致 |

**模式与组队方式**：

| 塔类型 | 自动匹配 | 组队方式 | 说明 |
| --- | --- | --- | --- |
| 固定塔（主线/DLC 之外的有限塔） | 是 | 塔前匹配 或 邀请 | 满员才开；1 人直接单人；**匹配队伍只打非排名 Run，不进榜（D-02）** |
| 赛季有限塔 | 是 | 塔前匹配 或 邀请 | 需赛季已开放；有限塔不设榜（D-03），匹配无排名影响 |
| 赛季无限塔 | **否** | **仅预组队（邀请/好友）** | **D-02 已确认**：排名口径要求阵容可控，禁止随机补位；`party_origin` 必须为 `PRE_MADE` |
| DLC 塔 | **否** | **仅邀请组队** | 不参与自动匹配；避免付费内容匹配池被稀释 |

**入队校验（全部通过才入队）**：

| # | 校验 | 对象 | 失败返回 |
| --- | --- | --- | --- |
| M-1 | 塔门已开启（塔门碎片/进度） | 全队每人 | `GATE_LOCKED` |
| M-2 | 发起者可挑战上界 ≥ 起始层 | **仅发起者** | `FLOOR_OUT_OF_RANGE` |
| M-3 | 赛季塔已开放且未冻结 | 全队 | `SEASON_CLOSED` |
| M-4 | 无活跃 Run、无进行中匹配 | 全队每人 | `ALREADY_IN_RUN` / `ALREADY_IN_QUEUE` |
| M-5 | 账号状态正常、无匹配冷却 | 全队每人 | `MATCH_RESTRICTED` |
| M-6 | 未被队内任何人拉黑 | 两两校验 | `BLOCKED_BY_MEMBER` |
| M-7 | `current_members == party_size`（满员） | 队伍 | `PARTY_NOT_FULL` |
| M-8 | 塔类型允许自动匹配 | 塔 | `MATCH_NOT_ALLOWED` |

> **不校验队员上界**（按已定行为）：只要求队员满足塔门/赛季/账号/黑名单；上界不足由发起者承担，进层后按 DS 规则处理。

**超时与失败**：

| 情况 | 处理 |
| --- | --- |
| 队列等待超时（默认 120s） | 客户端三选一：**继续等待**（+60s，最多 2 次）/ **放宽条件**（仅非排名，战力段 ±20%，不降人数）/ **取消**；服务端不自动降人数、不补 BOT、不跨人数 |
| DS 分配失败 | 回队首，`retry_count+1`，退避 3/6/12s，最多 3 次；仍失败则通知取消 |
| 队员掉线 | 15s 内重连可恢复 ticket；超时则整队出队并通知 |
| 进程重启 | ticket 保留，`lease` 过期前可续；cleaner 通知失效 |

**安全边界**：客户端不得指定成员、起始层、`run_seed`、`match_ticket_id`；`party_size` 以 Party 快照为准；服务端拒绝“少人开高人数局”“降人数开局”“跨塔复用 ticket”。

#### 2.3.2 沟通口径（D-COMM-01）

| 能力 | 结论 | 说明 |
| --- | --- | --- |
| 世界频道 | **不做** | 无公共广播频道、无全服喊话 |
| 公会/公会频道 | **不做** | 无公会组织、无公会战/公会仓库 |
| 内置语音 | **不做** | 语音由玩家自行使用 Steam 语音或系统语音；游戏不采集、不转发语音 |
| 私聊 | **不做** | 好友私聊由 Steam 客户端承担，游戏内不建独立私聊 |
| 队伍文字通道 | **做** | 仅当前 Run 的队伍；消息经 DS/网关转发，Redis 短存 30 分钟用于重连补发，不落持久库 |
| 快捷标记 | **做** | 敌人、位置、集合、危险四类；走 DS 事件，不进聊天记录 |
| 表情 | **做** | 被拉黑方之间屏蔽标记与表情（与 §5.8 拉黑一致） |
| 塔前匹配 | **做** | 见 §2.3.1 |
| 流派分享 | **做（分享码）** | 经队伍通道或 Steam 聊天传递，不设公共频道 |

**边界**：不新增聊天服务/进程，不新增 proto 聊天 RPC；不修改 Steam 好友关系；不做消息持久化与 7 天留存；“世界频道限频”“聊天存 TcaplusDB”等旧口径作废。

### 2.4 状态机

**Run 状态**

```mermaid
stateDiagram-v2
    [*] --> CREATED
    CREATED --> ALLOCATING: 选择 DS
    ALLOCATING --> ALLOCATED: 分配成功
    ALLOCATING --> FAILED: 超时/无容量
    ALLOCATED --> LOADING: DS 拉取 RunConfig
    LOADING --> ACTIVE: 全员连接/首层就绪
    LOADING --> FAILED: 资源版本不一致/加载失败
    ACTIVE --> SETTLING: 全员死亡/主动结束/达到赛季截止
    ACTIVE --> ABORTED: 全员掉线超时/DS 心跳丢失
    SETTLING --> SETTLED: 结算完成
    SETTLING --> FAILED: 签名/幂等/依赖失败
    SETTLED --> [*]
    FAILED --> [*]
    ABORTED --> [*]
```

**Member 状态**

```
INVITED → JOINED → READY → CONNECTED → DISCONNECTED → CONNECTED（重连）
                                      ↘ LEFT（主动离开/宽限超时）
CONNECTED/LEFT → SETTLED
```

规则：

- `StartRun` 要求 Party 内全部成员 `READY`，且每人通过 8008 封禁检查、8005 赛季检查、8001 等级检查。
- 运行开始后 Party 锁定阵容；`party_size` 以 `run_member` 快照为准。
- 队长在运行中离开，只转移队长，不结束 Run；Run 属于 `run_id`，不属于队长。
- 全员掉线超过宽限期 → `ABORTED`；已采集掉落按 §3.4 规则入库，但不写进度、不上榜。

### 2.5 进场时序

```mermaid
sequenceDiagram
    participant P as 玩家客户端
    participant GW as Gateway
    participant TC as 8003 TowerClimb
    participant SE as 8005 Season
    participant AC as 8008 AntiCheat
    participant AL as DS Allocator
    participant DS as Dedicated Server

    P->>GW: StartRun(party_id, tower_id, mode, tier, board_type)
    GW->>TC: StartRun（带 Steam 会话）
    TC->>SE: GetSeasonTower / 校验赛季与塔启用
    TC->>AC: CheckEligibility(每名成员)
    TC->>TC: 校验等级/解锁/无活跃 Run/阵容
    TC->>TC: 生成 run_id；普通模式派生 run_seed；周榜模式读取本周 ranked_seed
    TC->>TC: 创建 Run(CREATED)，写 ranked_week/ranked_seed
    TC->>AL: Allocate(run_id, build_version, region)
    AL-->>TC: ds_id + address + port
    TC->>TC: Run → ALLOCATED，写 run_member 快照
    DS->>TC: RegisterDedicatedServer + GetRunConfig(run_id, server_token)
    TC-->>DS: 塔/层/run_seed/ranked_week/ranked_seed/阵容/难度/版本/掉落快照哈希
    TC-->>P: JoinTicket（每人一份，60s）
    P->>DS: UDP 连接 + Ticket
    DS->>DS: 本地校验 Ticket/roster_hash/版本
    DS-->>P: 加载层、生成角色、开始
    DS->>TC: Heartbeat(run_id, state, floor)
```

**票据格式**（示意）：

```
ticket = base64url(payload) + "." + base64url(HMAC-SHA256(payload, session_secret))
payload = {
  v: 1, run_id, ds_id, party_id, steam_id, slot,
  roster_hash, iat, exp, nonce
}
```

- DS 用共享密钥本地校验，避免进场时回调 8003 造成单点；
- `nonce` 首次连接单次使用；重连使用新 `nonce`；
- `roster_hash` 与 DS 从 `GetRunConfig` 得到的阵容一致，防止票被挪用到别的 Run；
- 密钥按部署环境轮换，DS 与 8003 通过 KMS/配置中心获取。

### 2.6 断线重连时序

```mermaid
sequenceDiagram
    participant P as 客户端
    participant TC as 8003
    participant DS as DS
    P->>TC: ResumeRun(steam_id)
    TC->>TC: 查活跃 Run/Member 状态/宽限期
    TC-->>P: 新 JoinTicket（同一 run_id/ds_id/slot）
    P->>DS: 重新连接 + 新 Ticket
    DS->>DS: 校验 Ticket，恢复 Pawn（服务端快照）
    DS-->>P: 同步层/角色/敌人/战斗状态
    DS->>TC: MemberReconnected
```

| 参数 | 排名无限塔 | 非排名主线 |
| --- | --- | --- |
| DS 保留角色宽限期 | 180s | 300s |
| 票据有效期 | 60s（可续签） | 60s |
| 宽限内可重连次数 | 不限，但每次记录 | 不限 |
| 宽限超时 | 标记 LEFT；全员 LEFT → ABORTED | 同左 |
| 重连后位置 | DS 服务端快照，客户端不得指定；同 `run_seed` 布局不变 | 同左 |

**防利用规则**：

- 重连不重置怪物血量、不重置战斗计时、不刷新掉落；
- 掉线期间角色由 DS 以“无敌但不行动”的驻留状态保留，避免被怪打死；该状态不计入通关时间；
- 频繁掉线（如 10 分钟内 > 3 次）写入 8008 观察名单，不直接封禁；
- 主动退出与掉线区分：主动退出立即 LEFT，不可重连；掉线才触发宽限。

### 2.7 失败与补偿

| 场景 | 处理 | 数据结果 |
| --- | --- | --- |
| DS 分配超时（3s × 2 次） | Run → FAILED，释放 party 锁 | 无进度、无掉落 |
| DS 加载失败（内容版本不一致） | Run → FAILED，客户端提示更新 | 无进度；记录版本不匹配 |
| DS 心跳丢失（15s） | Run → ABORTED；以最后一个已签名 FloorCheckpoint 为准 | 保留已通关层进度与已采集掉落；不上榜 |
| 全员掉线超时 | Run → ABORTED | 同上 |
| 结算时 8004 不可用 | 8003 写 outbox，重试；Run 保持 SETTLING | 掉落延迟入库，不丢失 |
| 结算时 8005 不可用 | 8003 写 outbox，重试 | 榜单延迟更新；进度已落库 |
| 重复 SubmitRunResult | 以 `run_id` 幂等，返回首次结果 | 不重复发奖/上榜 |
| 赛季在运行中断开 | 已创建 Run 允许完成；超过赛季结束 +30min 强制按当前层结算 | 结果归创建时的 `season_id` |

### 2.8 信任链

```
Steam 登录 → 8007 校验会话 → 8003 签发 JoinTicket
    → DS 校验 Ticket（HMAC + roster_hash + 版本）
    → DS 产出 RunResult（Ed25519 或部署级 HMAC 签名）
    → 8003 校验签名/阵容/版本/幂等
    → 8004 CommitRunDrops（确定性校验 + 幂等）
    → 8005 校验 8008 eligibility 后写榜
```

任何一环缺失都不产生“可上榜”的结果。**DS 崩溃且无签名结果 → 不上榜**，只按最后检查点保留进度。

---

## 3. 战斗与掉落的权威模型（问题 2）

### 3.1 模式与权威矩阵

| 维度 | 单人（主线/赛季/无限塔） | 2–4 人联机 |
| --- | --- | --- |
| 运行宿主 | **DS** | **DS** |
| 布局权威 | **DS**（C++ runtime core / 预烘焙 manifest） | **DS** |
| 战斗权威 | **DS** | **DS** |
| 掉落判定 | **DS 判定 + 8004 校验入库** | **DS 判定 + 8004 校验入库** |
| 进度写入 | 8003（以 DS 检查点为准） | 8003（以 DS 检查点为准） |
| 排行榜资格 | 无限塔排名：是；主线/DLC/赛季有限塔：**否（D-03 首期不做速通榜）** | 赛季无限塔组队：是（仅 `PRE_MADE`，D-02） |
| 反作弊 | DS 遥测 + 8008 赛后审计 | DS 遥测 + 8008 赛后审计 |
| 失败/退出补偿 | 8003 状态机 + DS 检查点 | 8003 状态机 + DS 检查点 |

**结论**：

- **所有模式（含单人）一律使用 DS**：DS 是布局、怪物、战斗、掉落的唯一权威。单人不再保留 Standalone/Listen Server 本地权威分支。
- **客户端只做输入与表现**：本地预测仅用于移动/动画/冷却显示，伤害、命中、掉落、怪物状态一律以 DS 为准。
- **服务端 8 个 gRPC 进程不参与实时战斗**：只负责元数据、进度、背包、赛季、榜单、审计；实时伤害/AI/掉落判定全部在 DS。
- **不使用玩家主机 Listen Server**：避免房主作弊、主机迁移与 4 人碰撞不一致。
- **离线/Standalone 玩法不在本里程碑**：如后续需要，必须单独设计，且不得写入正式进度或排行榜；不能复用本方案的权威模型。
- 主线塔速通榜首期不做（D-03 已确认）：主线塔只走 DS 拿进度与掉落，不做计时榜；若未来要做，直接沿用 DS 模式，无需新增权威分支（见 §8 Q-5）。

### 3.2 DS 权威边界

| 项 | 权威方 | 客户端可做 | 客户端禁止 |
| --- | --- | --- | --- |
| 移动/朝向 | DS（CharacterMovement 校验） | 本地预测 + 回滚 | 超速、瞬移、穿墙 |
| 近战命中/无敌帧 | DS（实时碰撞 + 服务端 i-frame） | 播放挥砍/受击表现 | 客户端判定命中、跳过 i-frame |
| 远程/技能命中/闪避 | DS（命中/闪避数值判定） | 命中预表现、准星/预警 | 客户端上报命中、改命中率 |
| 体力/法力/技能冷却 | DS | UI 预测显示、本地前摇 | 改消耗、改冷却、连发 |
| 个人共鸣/全队羁绊 | DS | UI 数值预测显示 | 客户端加/扣共鸣、改羁绊 |
| 组合技确认窗口/降级释放/全队冷却 | DS | 展示窗口、确认输入 | 客户端决定确认人数、改冷却 |
| 技能释放/冷却/消耗 | DS（GAS 服务端激活） | 本地播放动画与冷却表现 | 改冷却、改消耗、连发 |
| 伤害/暴击/抗性 | DS | 显示飘字 | 上报伤害、改属性 |
| 怪物 AI/仇恨/阶段 | DS | 渲染与预警 | 改 AI、改怪物血量 |
| 掉落判定/归属 | DS 生成事件，8004 校验入库 | 显示与拾取交互 | 自造 `drop_uid`、改归属 |
| 层通关/进度 | DS 检查点 → 8003 | 显示进度 | 直接写进度 |
| 通关时间 | DS 单调时钟 | 显示 | 客户端计时作为排名依据 |
| 随机数 | DS（`combat_seed`/`floor_seed` 派生） | 无 | 提供种子 |

**实现要点**：

- 技能走 GameplayAbilitySystem：客户端只发 `TryActivateAbility`，DS 校验标签、冷却、消耗、距离、视线后激活；伤害只由 DS 的 GameplayEffect 执行。
- 移动校验：DS 检查最大速度、加速度、Z 轴、导航网格、瞬移阈值；异常累计触发 8008 采样上报，不即时踢人（避免误伤高延迟玩家）。
- 网络频率：DS tick 30Hz；技能/移动 RPC 做令牌桶限流；远处怪物与掉落物按相关性裁剪。
- 战斗随机：`combat_seed = SplitMix64(floor_seed XOR FNV1a64("combat"))`，仅 DS 持有；用于暴击、AI 选招、掉落 roll 的可复现审计。

### 3.3 客户端预测边界

| 可预测 | 不可预测（必须等 DS） |
| --- | --- |
| 移动、跳跃、朝向、动画 | 伤害数值、暴击、死亡判定 |
| 近战挥砍动画、受击表现、本地命中特效 | 近战是否命中、i-frame 是否生效、最终伤害 |
| 远程/技能前摇、弹道表现、冷却 UI | 命中/闪避结果、最终伤害、资源实际扣除 |
| UI 提示、预警圈、组合技窗口倒计时 | 组合技确认人数、降级档位、全队冷却 |
| 交互键按下 | 宝箱/门的最终开启结果 |
| 掉落物显示与拾取交互 | 掉落内容、掉落归属、是否入库 |

原则：**表现可以预测，结果必须等 DS**。预测错误时以 DS 快照回滚；不允许客户端“先扣血/先加物品/先扣资源”。

**具体边界**：

- 近战：客户端预测挥砍与受击动画，但命中由 DS 用实时碰撞 + i-frame 判定；客户端不得跳过 i-frame。
- 远程/技能：客户端预测施法前摇与弹道表现，命中/闪避/暴击由 DS 数值判定；客户端可用本地 RNG 只做特效抖动，不得用于结果。
- 资源：体力/法力/冷却的 UI 可先变化，最终以 DS 的 `resource_snapshot` 校正；不一致超过阈值时回滚 UI。
- 组合技：客户端可立即显示“已确认”按钮态，但确认人数、降级档位、是否释放、全队冷却一律等 DS 的 `ComboResolved`。

> 混合判定、DS 战斗状态、组合技 2s 窗口、延迟补偿与回放校验的完整方案见 §3.7。

### 3.4 掉落流水线

采用“**快照 + DS 确定性 roll + 8004 校验入库**”，避免战斗热路径同步 gRPC，同时保证 8004 是道具唯一写入方。

```mermaid
sequenceDiagram
    participant TC as 8003
    participant IT as 8004
    participant DS as DS
    participant P as 客户端

    TC->>IT: GetLootSnapshot(season_id, tower_id, content_version)
    IT-->>TC: snapshot(sha256 + 掉落表版本 + 掉落组权重)
    TC-->>DS: RunConfig 内携带 snapshot_sha + run_seed
    DS->>IT: GetLootSnapshot(snapshot_sha)（只读，校验哈希）
    IT-->>DS: 不可变快照内容
    DS->>DS: 击杀/开箱 → drop_uid = H(run_seed, floor, source_uid, roll_idx)
    DS->>DS: 按 PERSONAL 快照逐人确定性 roll，生成个人掉落 Actor
    P->>DS: 拾取交互
    DS->>DS: 记录 PickupEvent(run_id, drop_uid, steam_id)
    Note over DS: 每层通关写 FloorCheckpoint（含 pickup 摘要，DS 签名）
    TC->>IT: CommitRunDrops(run_id, run_seed, snapshot_sha, checkpoints, pickup_events, result_sig)
    IT->>IT: 校验 drop_uid 派生、掉落组可能集合、数量/稀有度上限
    IT->>IT: 幂等写入 item_instance（唯一键 run_id + drop_uid）
    IT-->>TC: granted / rejected 摘要
```

规则：

| # | 规则 | 目的 |
| --- | --- | --- |
| L-1 | `drop_uid = H(run_seed, floor_index, source_uid, roll_index, loot_scope)`；个人掉落再并入 `steam_id`，同一 Run 内唯一 | 可复算、可幂等、防重复 |
| L-2 | 只有 `PickupEvent` 中的掉落才入库；未拾取不掉落 | 符合 ARPG 习惯，减少无效数据；**D-04 已确认：未拾取不补发、不转邮件、不折算** |
| L-3 | 失败/中止时，已拾取掉落仍入库（8004 校验后） | 避免玩家“白打”；不可被利用刷取，因为掉落由 DS 事件与快照约束 |
| L-4 | 8004 校验 `drop_uid` 派生正确、`item_id` 属于该来源掉落组的可能集合、数量/稀有度不超上限；**并校验 P-14 档位约束：金/红档位出现 `TOWER_STONE` 一律拒绝** | 防 DS 被攻破或 bug 导致超发；不要求 8004 校验完整概率序列，但必须拦截非法整石路径 |
| L-5 | `(run_id, drop_uid)` 唯一键 + 幂等响应 | 重复结算不重复发 |
| L-6 | 掉落表快照按 `content_version` 不可变；热修需新版本号 | 保证校验一致 |
| L-7 | 保底/计数器按 Run 作用域，不读客户端存档；**整石保底与碎片保底分池** | 防读档刷保底；防跨池串保底 |
| L-8 | **联机个人掉落按玩家独立快照**：`loot_scope = PERSONAL` 时，`GetLootSnapshot` 返回“该玩家视角”的掉落组与保底状态，`drop_uid` 含 `steam_id`；`loot_scope = TEAM` 仅用于全队共享奖励（如开门道具、结算宝箱） | 同队不会互相抢掉落；每人掉落可独立复算 |
| L-9 | 个人快照的保底计数按 `(run_id, steam_id, pity_pool)` 独立推进，不共享 | 避免 4 人队互相“垫保底”；整石池与碎片池互不影响 |
| L-10 | `CommitRunDrops` 的 `pickup_events[]` 必须带 `owner_steam_id`，且与 `drop_uid` 内的 `steam_id` 一致 | 防把他人掉落记到自己账上 |

### 3.5 结算顺序

固定顺序，任一步失败进入 outbox 重试，不回滚前序已完成步骤：

1. DS 提交 `RunResult`（签名）：`run_id`、`floor_reached`、`elapsed_ms`、每层检查点摘要、成员存活/贡献、`content_version`、`mapgen_version`、`difficulty_table_version`、`loot_snapshot_sha`。
2. 8003 校验：签名、DS 身份、`run_id` 状态、阵容快照、赛季/塔/难度档、版本、幂等键。
3. 8003 写 `tower_run`/`run_member` 最终状态与 `(steam_id, tower_id)` 进度；无限塔写赛季最佳。
4. 8003 调 8004 `CommitRunDrops`；8004 入库道具并返回摘要。
5. 8003 调 8005 `SubmitRunResult`；8005 调 8008 `CheckEligibility`，通过后写榜。
6. 8003 记录结算完成；客户端拉取结算页。

**为什么不是 8005 直接收 DS 结果**：8005 不持有阵容/检查点/掉落快照，无法做完整校验；8003 是运行状态的唯一所有者。

### 3.6 与 AntiCheat 8008 的关系

8008 **不在战斗热路径**，也不做网关。它的角色是“赛后审计 + 资格闸门”：

| 输入 | 频率 | 内容 |
| --- | --- | --- |
| RunSummary | 每 Run 一次 | 塔/层/时间/人数/难度档/成员/检查点摘要/版本/`ranked_week`/`ranked_seed`/`layout_digest`/归一化输入 |
| CombatMetric（采样） | 每 10s 或每层 | DPS、承伤、技能 uptime、移动速度分布、异常事件计数 |
| ClientAttestation | 登录/开局 | EAC/VAC 状态、客户端完整性（由 8007/客户端上报） |
| 玩家举报 | 事件 | 被举报者、证据链接 |

| 输出 | 使用方 | 语义 |
| --- | --- | --- |
| `Eligibility` | 8003（开局）、8005（上榜） | `ELIGIBLE / QUARANTINED / BANNED` |
| `SuspicionScore` | 8005/运营 | 0–100，用于隔离而非直接封禁 |
| `Ban` | 8003/8007 | 禁止开局/登录 |
| `ViolationRecord` | 运营后台 | 证据、类型、严重度 |

策略：

- 排名结果先写 `season_floor_record`，`eligibility` 非 `ELIGIBLE` 时**不写公共榜**，只写隔离表；人工复核后可补上榜或删除。
- 8005 写榜前的资格检查走 Redis 缓存（TTL 60s）+ 8008 同步查询（200ms 超时）；超时则**排队重试，不先上榜**（fail-closed）。
- 封禁不即时踢出进行中的 Run（避免误封打断 4 人局）；结算时不上榜，道具按规则处理（通常保留，除非确认刷取）。
- 8008 只做统计与规则，不信任任何客户端上报的伤害/掉落/层数；这些值以 DS/8003 为准。
- 周榜 Run 额外校验 `ranked_week`/`ranked_seed`/`layout_digest` 是否匹配该周 golden；不匹配直接 `QUARANTINED`，不上周榜，主榜按合法部分处理。
- **反作弊面收敛（D-03）**：因为只有无限塔开榜，8005/8008 的“计时/结果签名/上榜资格”校验只作用于无限塔 Run；主线与有限塔不做速通计时审计（仍校验进度、掉落与结算幂等），改时间类作弊无上榜收益。

---

### 3.7 战斗、技能与联机同步权威

本节收口“近战实时碰撞 + 远程/技能数值判定”的混合模型，以及 DS 必须维护的战斗状态、组合技时序、延迟补偿与回放校验。

#### 3.7.1 混合判定模型

| 类型 | 判定方式 | 权威方 | 客户端职责 |
| --- | --- | --- | --- |
| 近战 | **实时碰撞 + 无敌帧（i-frame）**：DS 在服务端 tick 用攻击盒/受击盒判定；i-frame 由 DS 状态机维护 | DS | 挥砍/受击动画、本地命中特效；不得跳过 i-frame |
| 远程 | **命中/闪避数值判定**：`hit = roll < f(accuracy, evasion, modifiers)`；不依赖客户端弹道碰撞 | DS | 弹道表现、准星/预警；不得上报命中 |
| 技能 | **命中/闪避数值判定 + 效果结算**：单体/范围/持续效果均由 DS 结算 | DS | 前摇/施法表现、冷却 UI；不得上报伤害/命中 |
| 位移/击退/控制 | DS 校验后的结果状态 | DS | 预测表现，按快照回滚 |

**近战 i-frame 规则**：

- i-frame 由 DS 在闪避/技能/受击硬直时写入 `InvulnerableWindow{start_tick, end_tick, reason}`；近战判定时先查窗口，再算碰撞。
- 客户端可预测“无敌表现”，但不得本地判定免伤；DS 拒绝命中时客户端回滚受击表现。
- i-frame 不叠加，取并集；同一帧内“先 i-frame 后命中”按服务器 tick 顺序裁决，客户端不得用本地时间插队。

**远程/技能数值公式（服务端）**：

```
hit_chance = clamp(base_accuracy - target_evasion + distance_penalty + state_modifier, floor, cap)
roll       = deterministic_roll(combat_seed, cast_seq, target_uid, effect_index) % 10000
hit        = roll < hit_chance * 100
```

- `floor`/`cap`、距离惩罚、状态修正来自 `combat_rules_version`，由 8002 配置、DS 执行。
- 暴击/抗性/元素克制另开独立 roll 流，避免“命中 roll 消耗导致暴击序列变化”。
- 范围技能对每个目标单独 roll；目标顺序按 `target_uid` 排序，保证回放一致。

#### 3.7.2 DS 必须维护的战斗状态

| 状态 | 作用域 | 更新时机 | 复制/持久化 |
| --- | --- | --- | --- |
| 体力 `stamina` | 个人 | 冲刺/闪避/重击消耗；定时回复 | 仅 owner 复制；检查点不落库 |
| 法力 `mana` | 个人 | 技能消耗；回复 | 仅 owner 复制；结算摘要 |
| 技能冷却 `skill_cd[]` | 个人 | 技能激活/结束；CDR 快照 | owner 复制；重连快照 |
| 个人共鸣值 `personal_resonance` | 个人 | 命中/受击/技能触发；上限/衰减 | owner 复制；8002 结算校验 |
| 全队羁绊值 `team_bond` | 全队 | 协同击杀/组合技/救援；衰减 | 全队复制；检查点摘要 |
| 组合技窗口 `combo_window` | 全队 | 发起/确认/超时/释放/取消 | 全队复制；事件日志 |
| 组合技确认人数 `confirmed_count` | 全队 | 每次确认/掉线/超时 | 全队复制；不信任客户端计数 |
| 组合技降级档位 `combo_tier` | 全队 | 释放时按确认人数计算 | 全队复制；结算记录 |
| 全队冷却 `team_cd[]` | 全队 | 组合技释放时启动；不因掉线重置 | 全队复制；重连恢复 |

**规则**：

- 以上状态**只由 DS 写**；客户端只做 UI 预测。8002 只提供配置、公式和赛后结算校验，不参与逐帧状态。
- 体力/法力/冷却在 DS 用单调时钟；客户端 UI 倒计时允许误差，收到 `resource_snapshot` 后校正。
- 个人共鸣/全队羁绊的增减必须带 `source_event_id`，便于 8002/8008 复算；禁止无来源加值。
- 重连时 DS 下发 `combat_state_snapshot`（体力/法力/CD/共鸣/羁绊/团队 CD/组合技窗口），客户端不得用本地缓存覆盖。

#### 3.7.3 组合技：2 秒确认窗口、降级释放与掉线

**配置字段（8002 下发，DS 执行）**：

| 字段 | 含义 | 建议默认 |
| --- | --- | --- |
| `combo_id` | 组合技 ID | — |
| `required_participants` | 满编释放所需人数 | 2/3/4 按技能配置 |
| `min_participants` | 最低释放人数 | 2 |
| `confirm_window_ms` | 确认窗口 | **2000ms** |
| `confirm_ack_ms` | 单次确认服务端回执上限 | 250ms |
| `tiers[]` | 按确认人数的效果档位 | 2/3/4 人三档 |
| `team_cd_ms` | 全队冷却 | 按技能配置 |
| `cost[]` | 发起者/确认者消耗 | 按技能配置 |

**时序**：

```mermaid
sequenceDiagram
    participant P as 发起者客户端
    participant DS as Dedicated Server
    participant M as 队友客户端
    P->>DS: TryStartCombo(combo_id, cast_seq)
    DS->>DS: 校验存活/距离/资源/CD/队伍状态
    DS-->>P: ComboWindowOpened(window_id, deadline=now+2000ms)
    DS-->>M: ComboWindowOpened(window_id, initiator, tiers)
    M->>DS: ConfirmCombo(window_id)
    DS->>DS: 去重、记录 confirmed_count、扣确认者资源
    DS-->>M: ComboConfirmAck(window_id, confirmed_count)
    alt 全员确认或窗口到期且 >= min
        DS->>DS: 选择 <= confirmed_count 的最高档位，结算效果
        DS->>DS: 启动 team_cd，写事件日志
        DS-->>P: ComboResolved(window_id, tier, effects, team_cd)
        DS-->>M: ComboResolved(window_id, tier, effects, team_cd)
    else 确认人数 < min 或发起者掉线
        DS->>DS: 取消，退回未消费资源
        DS-->>P: ComboCancelled(window_id, reason)
        DS-->>M: ComboCancelled(window_id, reason)
    end
```

**超时与降级**：

| 场景 | 处理 |
| --- | --- |
| 2s 窗口到期，确认人数 ≥ `min_participants` | **按已确认人数降级释放**：取 `tiers` 中不超过确认人数的最高档 |
| 2s 窗口到期，确认人数 < `min_participants` | 取消，不释放；已扣资源退回 |
| 全员提前确认 | 立即释放，不等到 2s |
| 重复 `ConfirmCombo` | 幂等；同一 `steam_id` 只计 1 次 |
| 确认后、释放前掉线 | 从 `confirmed_count` 移除并重算；仍 ≥ min 则按剩余人数降级释放，否则取消 |
| 发起者掉线 | 立即取消窗口；不释放；已确认者资源退回 |
| 释放后掉线 | 组合技效果与全队 CD 继续；重连恢复 `team_cd` 剩余时间，不重置 |
| 窗口内被控/死亡 | 该成员确认无效；DS 广播 `ComboConfirmInvalid` |

**全队冷却**：

- 从 `ComboResolved` 时刻起算，绑定 `combo_id + roster_hash`；掉线、重连、团灭不重置。
- 冷却期间再次发起返回 `COMBO_ON_COOLDOWN`；客户端只显示，不得本地清零。

#### 3.7.4 延迟补偿、随机种子与回放校验

**近战延迟补偿**：

- DS 保存最近 1s 的受击者胶囊/位置历史（30Hz，约 30 帧）。
- 收到攻击输入时，按攻击者 `client_tick` 回退目标碰撞体，**最大回退 200ms**；超过上限用服务器当前位置，不无限回溯。
- i-frame 以服务器时间为准，不用客户端时间；回退只影响位置，不影响 i-frame 判定。
- 攻击者与目标距离在回退后仍需满足武器范围 + 容差；超范围拒绝并记录 `MELEE_OUT_OF_RANGE`。

**远程/技能 RNG**：

```
combat_seed = SplitMix64(FNV1a64(str(run_seed) + "#combat#" + floor_index + "#" + encounter_id))
cast_seed   = SplitMix64(combat_seed XOR FNV1a64(cast_seq + "#" + source_uid))
hit_roll    = deterministic_roll(cast_seed, target_uid, effect_index)
```

- `combat_seed`/`cast_seed` **只存在于 DS**；客户端不持有，不能预知命中。
- 每个 `cast_seq` 一个独立流；目标按 `target_uid` 排序，保证同输入同结果。
- 回放校验：DS 记录 `CombatEventLog`（输入、位置、i-frame、roll、结果、版本），计算 `combat_digest`；8008 抽样按同一 `run_seed + cast_seq` 重放，逐事件比对。
- 回放不一致先判版本/浮点 allowlist，再判作弊；不能直接封禁。

**必须等 DS 的结果**：命中/闪避、伤害/暴击、i-frame 是否生效、资源实际扣除、共鸣/羁绊变化、组合技确认人数/档位/全队 CD、掉落归属。
**客户端可预测**：移动、动画、前摇、弹道表现、UI 冷却、组合技窗口倒计时、本地命中特效（非权威）。

#### 3.7.5 8002 SkillSystemService 职责扩展

| 能力 | 归属 | 说明 |
| --- | --- | --- |
| 技能定义/等级/标签/消耗/冷却/CDR 上限 | 8002 | 配置版本化；DS 只读签名快照 |
| 共鸣定义/触发条件/加成/上限/衰减 | 8002 | 与技能标签同域；`player_resonance` 表归属 8002 |
| 羁绊定义/队伍加成/衰减 | 8002 | 配置与公式；运行时值由 DS 维护 |
| 组合技定义/人数档位/最低人数/窗口/全队 CD | 8002 | 配置；DS 执行 2s 窗口与降级 |
| 战斗公式版本 `combat_rules_version` | 8002 | 命中/闪避/暴击/抗性公式；DS 按版本执行 |
| 赛后战斗结算校验 | 8002 | 接收 8003 转交的 `combat_digest`/事件摘要，复算技能/共鸣/组合技贡献 |
| Run 编排/DS 分配/结算顺序 | 8003 | 不计算战斗公式 |
| 掉落判定/入库 | DS / 8004 | 8002 不写道具 |
| 榜单 | 8005 | 8002 不写榜 |

**边界**：8002 不参与实时 tick，不持有战斗状态；DS 在开局时拉取并缓存 `skill_config_version + resonance_config_version + combo_config_version + combat_rules_version`，Run 内冻结；8002 热更不能改变进行中的 Run。

#### 3.7.6 proto 变更方案（只提方案，不改契约）

| 契约 | 变更 | 关键字段 | 兼容 |
| --- | --- | --- | --- |
| `skill_system.proto` | 新增配置读取 | `GetSkillConfig(skill_ids, version)`、`GetResonanceConfig(version)`、`GetComboConfig(combo_ids, version)`、`GetCombatRules(version)` | 加法；旧共鸣 RPC 保留兼容窗口 |
| `skill_system.proto` | 新增校验/结算 | `ValidateLoadout(steam_id, loadout, versions)`、`ResolveCombatSettlement(run_id, combat_digest, combo_summary)` | 加法 |
| `session.proto` | RunConfig 增加版本 | `skill_config_version`、`resonance_config_version`、`combo_config_version`、`combat_rules_version` | 加法 |
| `tower_climb.proto` | 检查点/结算增加战斗摘要 | `combat_digest`、`combo_summary`、`resource_snapshot`、`iframe_violations` | 加法；旧字段保留 |
| `anti_cheat.proto` | 回放/审计输入 | `CombatReplay{run_id, floor_index, cast_seq, combat_digest, events[], versions}`、`combo_summary` | 加法；仅 DS/8003 上报 |
| `item.proto` | 不需要新增战斗字段 | 掉落仍走 `CommitRunDrops` | 不变 |

**字段级要求**：

- `ComboSummary`：`combo_id`、`window_id`、`initiator_steam_id`、`confirmed_steam_ids[]`、`confirmed_count`、`tier`、`released_at`、`team_cd_end`、`cancel_reason`。
- `ResourceSnapshot`：`stamina`、`mana`、`skill_cd_end_ms[]`、`personal_resonance`、`team_bond`、`team_cd_end_ms[]`。
- `CombatReplay`：`run_seed` 不落客户端；`combat_seed` 只落 DS/8008 审计库；客户端只拿 `combat_digest` 的短摘要。

#### 3.7.7 MP 门禁（战斗 / 道具经济）

| 门禁 | 载体 | 验收内容 | 阻断 |
| --- | --- | --- | --- |
| **MP-10 战斗权威门禁** | DS 单测 + 集成测试 + CI | 近战只由 DS 碰撞/i-frame 判定；远程/技能只由 DS 数值判定；客户端无结果写入入口；回退 ≤200ms；i-frame 不用客户端时间 | 是 |
| **MP-11 技能/组合技结算门禁** | DS + 8002 集成 + 回放测试 | 2s 窗口；按确认人数降级；<2 人取消；掉线重算；全队 CD 不重置；8002 配置版本冻结；资源只由 DS 扣 | 是 |
| **MP-12 道具与经济门禁** | 8004/8006 单测 + 集成 + 影子对比 + 掉落表静态校验 | 塔之石/碎片/消耗品/塔门碎片全部 `bound=true`；塔门碎片唯一；个人掉落每人独立且 `owner_steam_id` 一致；邮件 30 天过期与领取幂等；8004 不碰外观、8006 不写 `item_instance`；Steam 发放/撤销幂等；**P-14：蓝整石 300bp、紫 120bp、金/红整石=0 且无 `TOWER_STONE` entry；整石保底只含蓝/紫，金/红只产碎片；金红整石结算请求必须被拒** | 是 |

MP-10/MP-11/MP-12 与 MP-08/MP-09 同层登记；仓库现有门禁清单未定义这些编号时，以本文验收项为准。

### 3.8 道具与经济结构（8004 / 8006 边界）

本节收口“塔之石、碎片、消耗品、塔门碎片、邮件、外观”六类物品的归属、绑定、唯一性与联机掉落口径，并明确 8006 从 `TradingService` 改为 **Steam 外观库存与市场**后的调用边界。

#### 3.8.1 道具分类与归属

| 类别 | `item_type` | 归属 | 用途 | 绑定 | 存储 |
| --- | --- | --- | --- | --- | --- |
| 塔之石 | `TOWER_STONE` | 8004 | 塔层强化/解锁的成长材料（具体消耗规则由 8003 内容配置，不在本文定数值） | **全绑定** | `item_instance` |
| 塔之石碎片 | `TOWER_STONE_SHARD` | 8004 | 合成塔之石；可堆叠 | **全绑定** | `item_instance` |
| 消耗品 | `CONSUMABLE` | 8004 | 战斗/恢复/临时增益；`UseItem` 服务端扣减 | **绑定** | `item_instance` |
| 塔门碎片 | `TOWER_GATE_SHARD` | 8004 | 开启指定塔门/支线的前置道具 | **绑定 + 唯一** | `item_instance` + `tower_gate_unlock` |
| 外观 | `COSMETIC` | **8006** | 皮肤/武器外观/宠物外观等纯表现内容 | 由 Steam itemdef 决定 | **Steam Inventory** + 本地镜像 |
| 邮件附件 | — | 8004 | 运营补发、赛季排名奖励、补偿 | 随物品类型 | `item_mail` / `mail_attachment` |

**归属原则**：

- 有数值或进度意义的物品一律走 8004（MySQL 权威）；纯表现外观一律走 8006（Steam Inventory 权威）。**同一物品不得同时由 8004 与 8006 发放**。
- 8004 不调用 Steam Inventory；8006 不写 `item_instance`。跨域只能由 8003 编排（如“外观掉落”由 DS 判定后交 8006，“外观补偿”需要游戏内道具时由 8004 发邮件）。
- 外观不进入战力、掉落权重与榜单计算；8005 不读外观表。
- **塔之石的随机来源仅限蓝/紫档位（P-14：3.0% / 1.2%）**；金/红档位只出塔之石碎片，不存在整石掉落路径；固定奖励整石走 `TEAM` 固定奖励或邮件，不占掉落表。

#### 3.8.2 绑定与唯一性约束

| # | 规则 | 说明 |
| --- | --- | --- |
| B-1 | 塔之石、塔之石碎片、消耗品、塔门碎片**全部绑定** | 入库即 `bound=true`；**不提供解绑接口**；不可交易、不可赠予、不可挂 Steam 市场 |
| B-2 | 绑定只能由 8004 在入库事务内写入 | 客户端与 8003 不得传 `bound` 字段；请求体带该字段一律忽略并记录 |
| B-3 | 塔门碎片唯一键 `(steam_id, tower_id, gate_id)` | 同一玩家同一塔门最多持有 1 个；重复获得按配置折算为塔之石碎片并写流水 `GATE_SHARD_CONVERTED`，不允许静默丢弃 |
| B-4 | 塔门碎片不可堆叠、不可跨塔复用 | `gate_id` 与 `tower_id` 绑定；跨塔携带返回 `GATE_SHARD_MISMATCH` |
| B-5 | 塔之石/碎片/消耗品按 `max_stack` 堆叠 | 超上限返回 `INVENTORY_FULL`；不做自动销毁 |
| B-6 | 外观的 `tradable`/`marketable` 由 Steam itemdef 决定 | 游戏侧只读；不允许通过游戏接口改成可交易 |
| B-7 | 邮件附件 **30 天过期** | `expire_at = created_at + 30d`；过期未领取 → `MAIL_EXPIRED`，附件作废并写审计流水，不自动入库 |
| B-8 | 所有绑定/唯一性校验在 8004 事务内完成 | 先校验后写入；失败整体回滚，不留半条记录 |

#### 3.8.3 联机个人掉落

| 项 | 口径 |
| --- | --- |
| 掉落范围 | 联机默认 `loot_scope = PERSONAL`：同层同怪每个玩家**各自独立 roll**，互不可见、互不抢夺 |
| 快照 | `GetLootSnapshot` 支持 `(run_id, steam_id)` 视角：返回该玩家的掉落组、权重与保底状态；快照内容仍按 `content_version` 不可变 |
| 派生 | `drop_uid = H(run_seed, floor_index, source_uid, roll_index, "PERSONAL", steam_id)`；`TEAM` 范围不含 `steam_id` |
| 保底 | **分池保底**：整石保底只作用于可掉整石的档位（蓝/紫），金/红只走碎片保底；计数按 `(run_id, steam_id, pity_pool)` 独立推进，4 人队不共享 |
| 共享奖励 | 全队宝箱、开门道具等用 `loot_scope = TEAM`，全队一份；归属由 DS 按规则分配并写入 `owner_steam_id` |
| 拾取 | `PickupEvent.owner_steam_id` 必须与 `drop_uid` 内的 `steam_id` 一致；不一致返回 `DROP_NOT_ELIGIBLE` |
| 掉线 | 掉线玩家的个人掉落保留至 Run 结束；宽限期内重连可拾取；Run 结束仍未拾取则不入库（与 L-2 一致）；**不补发、不转邮件（D-04）** |

**P-14 档位与保底口径（道具与经济 14 项数值定稿）**：

| 档位 | 整石掉率 | 可掉整石 | 保底池 | 保底产物 |
| --- | --- | --- | --- | --- |
| 蓝 | **3.0%（300bp）** | 是 | `WHOLE_STONE_PITY` | 塔之石 |
| 紫 | **1.2%（120bp）** | 是 | `WHOLE_STONE_PITY` | 塔之石 |
| 金 | **0（禁止）** | **否** | `SHARD_PITY` | 塔之石碎片 |
| 红 | **0（禁止）** | **否** | `SHARD_PITY` | 塔之石碎片 |

规则：

- **金/红不存在整石掉落路径**：掉落快照中金/红档位的任何 entry 都不得引用 `TOWER_STONE`；发布期校验（内容门禁）与结算期校验（8004）双向拦截，见 MP-12。
- 整石保底只对蓝/紫生效；金/红只能通过碎片保底获得 `TOWER_STONE_SHARD`。**不得**用“金红累计整石保底”这类跨池计数。
- 蓝/紫未出整石时，是否同步累计碎片保底由掉落表配置（`pity_pool` 显式声明），不默认开启。
- 保底阈值 `pity_threshold` 与掉率一样属于掉落表配置，随 `content_version` 冻结；本文只锁定“金红整石=0、蓝 300bp、紫 120bp”与分池原则，不写死阈值数值。
- 保底计数在 Run 结束时清零，不跨 Run 继承；掉线不清零，重连继续。
- **非随机固定奖励**（赛季首通、排名奖励、运营补发）可以发整石，但不属于掉落表，必须走 `TEAM` 固定奖励或 8004 邮件，且不参与 P-14 概率与保底。
- **未拾取不计产出（D-04 已确认，2026-12-23）**：Run 结束时未产生 `PickupEvent` 的个人掉落直接作废，**不补发、不转邮件、不折算**。因此 P-14 的 3.0% / 1.2% 描述的是 **roll 概率**，玩家到手期望还要乘拾取率；运营侧按 `已入库 drop_uid 数 ÷ 快照产出 drop_uid 数` 记录“拾取放弃率”，用于判断掉率体感是否被拾取行为稀释。

#### 3.8.4 邮件与过期

| 项 | 规则 |
| --- | --- |
| 来源 | 运营补发（`GrantByMail`）、赛季排名奖励、退款/异常补偿、系统公告附件 |
| 掉落补发 | **不做**：未拾取掉落不生成邮件（D-04）；邮件量只由运营补发、赛季奖励、退款/补偿与公告决定，与掉落产出解耦 |
| 过期 | 附件 30 天；正文过期后保留 7 天只读供客服核查，随后归档 |
| 领取 | `ClaimMail(steam_id, mail_id, idempotency_key)`；服务端按附件逐项入库，幂等键 `(mail_id, steam_id)` |
| 背包满 | 返回 `INVENTORY_FULL`，**不部分领取、不静默丢弃**；邮件保持未领取直到过期 |
| 过期处理 | 写 `item_ledger`（`change_type=MAIL_EXPIRED`，`delta=0`）用于审计；不补发、不折算（运营需在过期前处理） |
| 撤回 | 未领取邮件可由运营撤回（`RevokeMail`），已领取不可撤回，只能走 `RollbackRunDrops` 类补偿 |
| 客户端 | 只读列表与领取；不得本地删除邮件或修改 `expire_at` |

#### 3.8.5 8006：Steam 外观库存与市场

**定位**：外观目录 + Steam Inventory 授权与发放 + 市场成交对账 + 退款/撤销同步。**不做玩家间交易**（无挂单、无撮合、无游戏内拍卖行、无 RMT 通道）。

| 能力 | 实现方 | 边界说明 |
| --- | --- | --- |
| 外观定义（`itemdefid`、稀有度、是否可交易） | Steamworks 后台 + 8006 目录 | 游戏不自定义价格与市场规则 |
| 外观发放 | 8006 → Steam Inventory Service | 幂等键 `(run_id, drop_uid)` 或 `(steam_id, grant_id)`；失败进 outbox 重试 |
| 库存查询 | 8006 → Steam Inventory（`GetAllItems`/Web API） | 本地 `cosmetic_inventory` 只是镜像，冲突以 Steam 为准 |
| 游戏内外观合成/兑换 | 8006 → `ExchangeItem`/`ConsumeItem` | 仅限预定义配方；不产生可交易新物品，除非 itemdef 允许 |
| 上架/定价/成交 | **Steam Community Market（Valve）** | 8006 **没有挂单 API**；只做库存变化对账，不承诺逐笔实时事件 |
| 购买（直购） | Steam 物品商店 / MicroTxn | 8006 只处理授权结果与发货幂等 |
| 退款 | Steam 退款流程 | 8006 接收回调或对账发现回收后，幂等置 `REVOKED`；已消耗/已装备外观不做游戏内回收 |

**外观掉落链路**：

```mermaid
sequenceDiagram
    participant DS as DS
    participant TC as 8003
    participant CO as 8006
    participant ST as Steam Inventory
    participant C as 客户端
    DS->>TC: FloorCheckpoint / RunResult（cosmetic_drops[]）
    TC->>TC: 校验 run 状态、签名、掉落范围
    TC->>CO: GrantCosmetic(steam_id, cosmetic_id, run_id, drop_uid)
    CO->>ST: AddItem/GenerateItems（幂等）
    ST-->>CO: item_id / 结果
    CO->>CO: 写 cosmetic_grant + 镜像
    CO-->>TC: granted / duplicate / failed
    TC-->>C: 结算页展示外观
```

**市场成交与退款口径**：

- 玩家在 Steam 市场转手外观时，8006 不参与撮合、不抽成、不记录买卖双方；只在下一次对账时更新 `cosmetic_inventory.owner_steam_id`。
- 8006 的账本只记录“本服务发放/撤销”的事件，**不充当交易账本**；客服争议以 Steam 侧记录为准。
- 退款：若物品尚未发货 → 取消发放；已发货未使用 → 按 Valve 回收结果置 `REVOKED` 并写审计；已装备/已消耗 → 不回滚游戏内表现，只标记状态，避免出现“退款后仍可用”或“误删玩家资产”。
- 退款/撤销**不影响**战力、进度、掉落与榜单；外观无数值，这是选择 Steam 库存承载外观的前提。

#### 3.8.6 迁移影响与风险（摘要）

| 服务 | 迁移影响 | 主要风险 | 详见 |
| --- | --- | --- | --- |
| 8004 ItemService | 契约扩到道具/碎片/塔门碎片/邮件/流水；新增 `item_mail`、`mail_attachment`、`tower_gate_unlock`；个人掉落快照需 `run_id + steam_id` 视角；`bound` 入库即真 | 邮件过期争议、塔门碎片重复发放、个人快照与共享奖励口径混淆、背包满导致领取失败 | §6.5 M11、§8 R-24–R-26 |
| 8006 CosmeticService | 由交易服务改为外观库存与市场；`trading.proto` 退役、新增 `cosmetic.proto`；Steam Inventory 沙箱与生产隔离；本地镜像对账 | Steam 回调丢失/重复、退款撤销与镜像不一致、itemdef 可交易配置误配、市场无逐笔事件导致客服口径差 | §6.5 M12、§8 R-27–R-28 |

#### 3.8.7 三类成长材料（塔之心核 / 技能秘典 / 赛季材料）

| 材料 | `item_id` | `item_type` | 用途 | 获取 | 消耗 | 过期 |
| --- | --- | --- | --- | --- | --- | --- |
| 塔之心核（突破材料） | **`3001`** | `HEART_CORE` | 等级上限突破 | 内容配置发放（掉落表/邮件，本文不定掉率） | **基础上限 60；突破点 60/70/80/90/100/110 共 6 次，每次 +10，依次到 70/80/90/100/110/120**；消耗 2/3/2/3/2/3（初/中/高各 5，共 15），**必成** | 永久 |
| 技能秘典 | **`2001`** | `SKILL_TOME` | 解锁高级常驻变体 | **首领层 4%，每层最多 1 本** | 每个变体 1 本 | 永久 |
| 赛季材料 | **`2002`** | `SEASON_MATERIAL` | 解锁赛季变体 | 每赛季产出 20 个 | 每个赛季变体 5 个 | **赛季结束作废，提前 7 天邮件提醒** |

`item_id` 为正式编号（2026-12-22 定稿）：**2001 技能秘典、2002 赛季材料、3001 突破材料（塔之心核）**。三者互不互通、无转换配方；本节以外不再定义其它材料编号。

**共同约束**：全部绑定、金币买不到、不回收、不交易；独立“材料”页，**不占消耗品 20 格与仓库 100 格**；同种堆叠 999。

| 裁定项 | 结论 | 影响级别 |
| --- | --- | --- |
| `item_type` 扩展 | 新增 3 个枚举值（`HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL`）；不加新大类 | 加枚举 |
| 材料页 | 用 `container=MATERIAL` 区分；**复用 `GetInventory`** 加 `category`/`container` 过滤，不新增分页 RPC | 加字段 |
| 过期 | `item_instance.expires_at`（NULL=永久）；仅赛季材料写 `season_end_at`；每日过期任务 + 提前 7 天邮件（`source=SEASON_MATERIAL_EXPIRY`） | 加字段 + 改表 |
| 突破消耗归属 | **规则在 8001**（等级/突破点/必成校验），**扣减在 8004**（`ConsumeItems` 原子批量）；8001 不写 item 表；幂等 `(steam_id, breakthrough_point)`；失败回滚 8001 状态 | 加 RPC（8004 内部） |
| 秘典消耗 | 8002 判定变体解锁，8004 扣 1 本；幂等 `(steam_id, variant_id)` | 加 RPC（8004 内部） |
| 秘典掉落 | `loot_scope=TEAM`，**每层一次 4% roll，`floor_cap=1`**，不按人 roll；与 P-14 个人掉落分开；归属由 DS 分配 | 加字段 |
| 赛季材料 | 产出 20/赛季由 8005/8003 编排（任务/邮件）；赛季结束统一作废；与秘典**不互通**（不同 `item_id`，无转换配方） | 改表 |
| 金币买不到 | 商店 SKU 不含这三类；8004 拒绝 `source=SHOP` 的入库；运营只能用邮件/掉落 | 无需变更（校验） |

> 赛季材料过期不做“折算回收”，避免与“不回收”冲突；过期前 7 天邮件提醒为唯一补救窗口。

## 4. 赛季无限塔层（问题 3）

### 4.1 生成模型：预烘焙 + 运行时确定性拼装

结合地图生成增补的离线生产管线，运行时**不再做 Python 几何合成**，改为：

| 内容类型 | 生成方式 | 运行时行为 |
| --- | --- | --- |
| 主线/DLC 固定塔（6/8/10/12 层） | 离线全量预烘焙，每层一份 manifest + 资产，随基础包/DLC 交付 | **DS 加载 manifest 并校验 sha256**；客户端只按 DS 快照做表现装配；全服同图 |
| 赛季有限塔 | 离线全量预烘焙，随赛季内容包交付 | 同上 |
| 赛季无限塔（全部层） | 离线产出“层段模块库”（房间/走廊/机制模块）+ 主题资产；**不按层预烘焙** | **DS 用 C++ 拼装器按 `run_seed` 选模块 + 变换**；客户端只按 DS 下发的模块 ID/变换装配；同队一致、新 Run 有变化 |

**实现落点**：DS 侧为 C++ runtime core（RNG、语素选择、房间图、怪物布点、连通性/覆盖门禁），与离线 Python core 共用 golden sample 逐位对齐；Python core 只做离线生产/校验，**不进入 DS 运行时**。对齐方法与 CI 门禁见地图生成增补 v1.3 §4.7 与 M-13。

拼装器约束：

- 只做**整数/定点**选择与变换，不做浮点几何布尔；模块端口（门/走廊）预定义，拼装只做合法连接；
- 每层模块数量、连通性、Boss/精英位置由难度表与种子共同决定；
- 拼装结果生成 `layout_digest`，随 `FloorCheckpoint` 上报；客户端表现装配后校验 digest，仅作一致性告警，不影响 DS 权威；不一致则重拉资源并上报；
- 运行时预算：拼装 < 200ms，装配 < 800ms，整层可操作 < 1.5s（与地图生成增补 v1.3 C-14 结论一致）。

### 4.2 种子链（在地图生成增补 §3.5 基础上扩展）

地图生成增补已冻结 `SplitMix64 + FNV-1a` 的实现文档版本，并规定 `tower_seed` 不含 `steam_id`。本文继承该公式，补充 Run 维度：

```
# 固定塔（主线/DLC/赛季有限塔）：全服同图，可预烘焙
tower_seed  = SplitMix64(FNV1a64(theme_id + "#" + tower_id))
floor_seed  = SplitMix64(FNV1a64(str(tower_seed) + "#floor#" + str(floor_index) + "#" + branch_id))
retry_seed  = SplitMix64(floor_seed XOR FNV1a64("retry#" + str(attempt)))

# 赛季无限塔（普通）：每个 Run 不同，同队一致，可复现
season_tower_seed = SplitMix64(FNV1a64(season_id + "#" + tower_id + "#" + content_version))
run_seed          = SplitMix64(FNV1a64(str(season_tower_seed) + "#run#" + run_id))
floor_seed        = SplitMix64(FNV1a64(str(run_seed) + "#floor#" + str(floor_index) + "#" + branch_id))
drop_seed         = SplitMix64(floor_seed XOR FNV1a64("drop#" + source_uid + "#" + roll_index))

# 赛季无限塔（每周 ranked）：全服同周同图，用于巅峰榜
ranked_seed = SplitMix64(FNV1a64(str(season_tower_seed) + "#ranked#" + ranked_week + "#" + content_version + "#" + module_pool_version))
run_seed    = ranked_seed   # 周榜 Run 直接使用，不再掺 run_id
```

| 维度 | 是否进入种子 | 理由 |
| --- | --- | --- |
| `season_id` | 是（无限塔） | 赛季隔离；同赛季同塔共享基准 |
| `content_version` | 是（无限塔） | 内容热修后不复用旧几何 |
| `run_id` | 普通模式：是；周榜模式：**否** | 普通模式每次挑战不同；周榜必须全服同周同图才能横向比较 |
| `ranked_week` | 是（仅周榜） | 每周轮换一次布局；周内固定 |
| `steam_id` | **否** | 保证同队同图、同周榜同图；单人/组队同层几何一致 |
| `party_size` | **否** | 只影响数值与机制密度，不影响几何；否则排名不可比 |
| `difficulty_tier` | **否** | 同上；只影响数值，不影响几何 |
| `floor_index` / `branch_id` | 是 | 层与支线隔离 |
| `attempt` | 仅重试/重生 | 门禁失败重试不改变正式层结果 |

**安全要求**：

- `run_id` 必须由 8003 用 CSPRNG 生成，客户端不可指定；
- 客户端不预生成、不持有可用于生成的 `run_seed`/`ranked_seed`；二者只下发给 DS，客户端仅接收 DS 复制/下发的布局与实体；
- 同队成员由 DS 复制同一份布局与实体；客户端不接触 `run_seed`/`ranked_seed`，也不本地拼装；
- 无限塔不按层预烘焙：所有层由 DS 从模块库按 `run_seed` 拼装；固定塔仍全量预烘焙；
- 周榜的 `ranked_seed` 在周开始时由 8003/8005 统一发布并冻结，客户端至多看到“本周榜”标识，不接触种子；
- 主线塔的 `tower_seed` 只由 `theme_id + tower_id` 决定；内容更新通过 manifest 版本与内容包控制，已通关层几何保持不变。

**重复挑战的随机范围**：

| 随 `run_id` 变化（普通模式） | 不随 Run 变化（两种模式） |
| --- | --- |
| 模块选择、旋转、连接顺序 | 塔主题、赛季、层数规则、Boss/精英节奏 |
| 房间尺寸/形态的具体组合 | 难度曲线、人数缩放、难度档倍率 |
| 怪物点位、怪物池内取样、精英/Boss 所在模块 | 怪物池预算、掉落表、奖励规则 |
| 环境词缀、宝箱/POI 位置（在预算内） | 模块库版本、内容版本、门禁规则 |

**可复现边界**：

- 普通模式：同一 `run_id + run_seed` 在 DS 重连、重放、审计时必须得到同一布局；新 Run 换 `run_id` → 新 `run_seed` → 新布局。
- 周榜模式：同一 `ranked_week + ranked_seed` 全服所有队伍同图；同周内重复挑战布局不变，周切换后换新种子。
- 客户端不持有可用于生成的种子，不能预生成或挑选布局；`run_seed`/`ranked_seed` 只用于复现、审计与周榜校验，**不进入任何分榜键**。

### 4.3 与地图生成增补的对接与修订

**继承**：

| # | 继承项 | 说明 |
| --- | --- | --- |
| I-1 | `SplitMix64 + FNV-1a` 种子公式与 `tower_seed/floor_seed` 派生 | 跨进程逐位可复现 |
| I-2 | 固定塔 manifest `schema: mapgen/1.0`、`tower/floor/branch_plan`、`monsters/vegetation/entrance/exit`、`sha256`；无限塔模块库与 canonical 样例 | 作为内容与运行时唯一结构化契约；无限塔不产出按层 manifest |
| I-3 | 离线扩散生产 + 门禁 + 资产装配分层 | 运行时零推理、零 Python 依赖 |
| I-4 | 服务端 `TowerGenerator` 降级为参数提供者，不下发布局 | 解决旧 C-01/C-02 |
| I-5 | 客户端 `FFloorLayout` 增加 `FloorSeed/ThemeId/ManifestPath/ModulePoolRef/LayoutDigest` 只读字段 | 与现有 `TowerManager` 兼容；布局仍由 DS 复制 |
| I-6 | 反作弊上报层摘要 | 改由 DS 上报；客户端只提供 EAC 证明；复用 8008 字段 |

**修订**（因 4 人联机而必须改）：

| # | 地图生成增补的原假设 | 本文修订 | 理由 |
| --- | --- | --- | --- |
| R-1 | “当前玩法是单人爬塔，无多人同图需求”（§1.4） | 4 人同 Run 必须同图；DS 是运行时布局权威 | 多客户端各自生成会碰撞/导航不一致 |
| R-2 | 运行时由客户端 Python core 生成布局（§2.3） | 运行时改为 DS 加载/拼装；Python core 退居离线生产与黄金样本 | Python 不进 DS；DS 需要碰撞/导航权威；客户端不可信 |
| R-3 | A-2 推荐“全服同图”，未区分内容类型 | 拆成三口径：固定塔全服同图；普通无限塔按 Run 分叉、同队一致；周榜无限塔全服同周同图 | 固定塔可预烘焙；普通模式要新鲜感；周榜要横向可比 |
| R-4 | A-1 “塔=有限 10 层”与“无尽”二选一 | 混合模型：32 座有限塔 + 赛季无限塔是两种 `tower.kind` | 直接匹配新需求 |
| R-5 | C-03 BOSS/精英节奏三套口径 | 统一：有限塔 Boss 在末层；无限塔每 10 层 Boss、每 5 层精英 | 消除三套规则 |
| R-6 | C-04 怪物列表双产出 | DS 权威：8003 给怪物池/预算，DS 在层内布点；客户端只装配 | 解决“服务端怪 + 本地怪”两套 |
| R-7 | C-14 运行时 1000ms 生成 + 装配余量不足 | 预烘焙/拼装 < 200ms + 装配 800ms | 给进场留出余量 |
| R-8 | 原增补无排名归一化与周榜概念 | 主榜用 `effective_floor`（D 方案，±10%）；周榜用固定 `ranked_seed` | 不拆种子组也能控制方差，同时保留同图竞技 |

**golden 对齐**：离线 Python core 产出两类 golden——固定塔 manifest/`floor_seed`/怪物格点/门禁结果/digest；无限塔模块库清单 + 多个 `run_seed`/`ranked_seed` 的期望拼装结果（canonical JSON、模块选择、`layout_digest`、`layout_difficulty_index`）。DS 的 C++ runtime core 在 CI 中按同一 `run_seed`/`ranked_seed` 重放并逐字段比对。RNG、整数索引、排序、枚举必须逐位一致；浮点几何只来自预烘焙模块资产，不参与运行时重算。任何差异必须先判定为实现 bug；不可比字段须进显式 allowlist，不能默认忽略。golden 与 `mapgen_version + content_version + module_pool_version` 绑定，公式/模块库/排序变更必须升版本并重生成。8005 的归一化权重另由 `difficulty_normalization_table_version` 的 golden 用例覆盖（含 ±10% 钳制边界）。

**新增冲突**（登记，不在本文改源）：

| # | 冲突 | 证据 | 处置建议 |
| --- | --- | --- | --- |
| C-16 | 8004 身份不一致 | `service_config.json` 8004=SkillResonance；新需求 8004=ItemService | **v1.4 已关闭（D-V2-8004）**：8004 改名 ItemService、端口不变；共鸣并入 8002；按 V2 服务边界文档 M-V2-01–05 迁移 |
| C-17 | `tower_climb.proto` 无 `tower_id`/`run_id`/`mode`/`tier` | `Server/Common/proto/tower_climb.proto` | 加法式扩展，见 §6.2 |
| C-18 | `player_tower_progress` 以 `steam_id` 为唯一主键 | `DataLayer/MySQL/schema.sql` | 新建 v2 表，主键 `(steam_id, tower_id)`；旧表只读保留 |
| C-19 | 地图生成增补 v1.0 以客户端为布局真相 | 增补 §1.4/§2.3 | **v1.1 已关闭**：地图生成增补同步修订为 DS 唯一权威；客户端只读 |
| C-20 | 现有 `TowerGenerator` 使用 `std::random_device` | `Server/Services/TowerClimb/src/TowerGenerator.cpp` | 迁移 M-03 一并替换为确定性种子；无限塔不再由该生成器布局 |
| C-21 | 现有 `LeaderboardManager` 使用全局 Redis key `leaderboard` | `Server/Services/Season/src/LeaderboardManager.cpp` | 改为按赛季/塔/模式/人数/难度分榜；周榜另加周 key；旧 key 归档 |
| C-22 | `GenerateFloorResponse.monster_ids` 为 `uint32`，manifest 怪物 id 为 string | proto + manifest 样例 | 增加 id 映射表；或新增 string 字段，旧字段保留兼容 |
| C-23 | C++ runtime core 与 Python core 可能漂移 | 地图生成增补 v1.3 §4.7 | 建立 golden 逐位对齐 CI；差异必须归因为 bug 或显式 allowlist |
| C-24 | v1.2 的 `seed_group` 分榜与“归一化主榜 + 周榜”决策冲突 | 本文 v1.2 §4.6；地图生成增补 v1.2 §3.5 | **v1.3 已废止**：取消 `seed_group`；主榜按塔/难度/人数分榜并用 `effective_floor` 归一化；周榜用 `ranked_seed`；种子不进分榜键 |

### 4.4 难度曲线

难度由**数值曲线 + 机制密度 + 人数缩放 + 难度档**四部分组成，几何不随难度变化。

**基础数值锚点**（建议初值，需战斗策划标定；层间按对数线性插值）：

| 层 | 1 | 10 | 25 | 50 | 75 | 100 | 150 | 200 | 300 | 500 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 怪物生命倍率 | 1.00 | 2.20 | 5.00 | 14.0 | 30.0 | 62.0 | 210 | 650 | 4,200 | 60,000 |
| 怪物伤害倍率 | 1.00 | 1.60 | 2.80 | 5.50 | 9.00 | 14.0 | 30.0 | 60.0 | 200 | 1,800 |
| 机制预算（新增机制数） | 0 | 1 | 2 | 3 | 4 | 5 | 7 | 9 | 12 | 15 |

**难度档倍率**：

| Tier | 生命 | 伤害 | 掉落/积分 |
| --- | --- | --- | --- |
| NORMAL | ×1.00 | ×1.00 | ×1.00 |
| HARD | ×1.35 | ×1.25 | ×1.30 |
| NIGHTMARE | ×1.80 | ×1.55 | ×1.70 |

**组队缩放**（`n` = 2–4）：

```
HP_mult   = 1 + 0.50 × (n - 1)     # 4 人 = 2.5×
DMG_mult  = 1 + 0.25 × (n - 1)     # 4 人 = 1.75×
Mechanic  = 基础机制预算 + (n >= 3 ? 1 : 0)
Reward    = 1 + 0.15 × (n - 1)     # 4 人 = 1.45×
```

**曲线约束**：

- 每 5 层精英、每 10 层 Boss；Boss 层机制数 +2，且必须有至少一个可打断/可躲机制；
- 层数增长不能只堆血量：每 25 层引入一个新机制标签（环境、词缀、特殊怪），每 50 层做一次机制组合检查；
- 软上限：300 层后数值增长趋缓，靠机制与词缀维持挑战，避免“只有数值”；
- 单层最短通关时间用于反作弊下限（例如 `max(20s, 8s + 1.5s × floor)`），低于下限的结果进入 8008 隔离；
- 难度表必须有 `difficulty_table_version`，写入 `tower_run` 与榜单记录，热修不追溯旧 Run。

**布局难度指数 `layout_difficulty_index`（内容侧 D 方案，D-16 已确认）**：

- 输入三项，均由 DS 在层生成后从布局事实中提取并签名上报：`affix_count`（环境/机制词缀数）、`layout_penalty`（布局惩罚，按路径长度/回头路/无效房间占比归一化到 0–1）、`elite_ratio`（精英数量 / 同层基准精英数；无精英层取 1.0）。
- 默认权重（内容侧标定，写入 `difficulty_normalization_table_version`；**仅服务端/内容侧可见**）：

```
delta = 0.04 × affix_count + 0.06 × layout_penalty + 0.05 × (elite_ratio - 1)
delta = clamp(delta, -0.10, +0.10)          # 钳制 ±10%
layout_difficulty_index = 1 + delta          # 范围 0.90–1.10
```

- **对外公示口径（D-15 配套）**：公示 `layout_difficulty_index = 1 + clamp(词缀项 + 布局惩罚项 + 精英项, -10%, +10%)` 的存在、三项输入语义与 ±10% 上限；**不公示 `layout_penalty` 的具体权重**，也不公示内部权重表。
- Run 级指数取“到达最高层及之前各层”的加权均值；`tower_run` 存 Run 级值，`run_floor_checkpoint` 存逐层值。
- **D-16：只用于主榜归一化与展示**：8005 计算 `effective_floor = floor_reached × (1 + delta)`，`normalized_elapsed_ms = elapsed_ms / (1 + delta)`；实际 `floor_reached`、**结算档位（按原始层数）**、掉落与成就判定**全部使用原始值**，不受指数影响。
- 8005 必须按 `difficulty_normalization_table_version` 重算并校验 DS 上报值；客户端不得计算或上报。
- 指数不足以修正极端布局差异时，由 8008 标记异常并人工复核，不允许 8005 私自扩大钳制范围。

### 4.5 层记录

| 数据 | 存储 | 粒度 | 保留 |
| --- | --- | --- | --- |
| Run 摘要 | MySQL `tower_run` | 每 Run 一行，含 `run_seed`/`ranked_week`/`ranked_seed`/`layout_difficulty_index`/`effective_floor`/`normalized_elapsed_ms` | 热 90 天，归档 1 年 |
| 成员快照 | MySQL `run_member` | 每 Run × 成员 | 随 Run |
| 层检查点 | MySQL `run_floor_checkpoint`（或 Tcaplus） | 每 Run × 层，含 `layout_digest`/`layout_difficulty_index` | 30 天，聚合后归档 |
| 掉落事件 | MySQL `run_drop_event`（或 Tcaplus） | 每 Run × 掉落 | 30 天，入库后聚合 |
| 赛季主榜最佳 | MySQL `season_floor_record` | 每榜成员 × 赛季 × 模式 × 人数 × 难度 | 永久（归档） |
| 周榜最佳 | MySQL `season_ranked_weekly_record` | 每榜成员 × 赛季 × 周 × 模式 × 人数 × 难度 | 赛季 + 30 天，随后归档 |
| 榜单 | Redis ZSET + MySQL 归档 | Top N + 个人窗口；主榜与周榜分 key | 赛季/周 + 30 天 |
| 遥测 | TcaplusDB（可选）/ MySQL | 采样 | 30 天 |

**写入策略**：

- 进度（`player_tower_progress_v2`）每层通关写一次，不依赖 Run 结束；
- 主榜最佳只在 Run 结算时更新，避免中途退出刷记录；按 `effective_floor` 降序、`normalized_elapsed_ms` 升序取最优；
- 周榜只在 `mode=RANKED_WEEKLY` 且 `ranked_week/ranked_seed` 匹配当前周时写入；每周重置；
- 层检查点用于崩溃恢复，不直接作为榜单依据；
- 所有写操作带 `run_id` 幂等键，重复提交返回首次结果；
- `run_seed`/`ranked_seed` 在 Run 创建时生成并冻结，重连/重放不得改变；二者**不进入分榜键**，只用于复现、审计与周榜校验。

### 4.6 排行榜

**榜单结构**：

| 榜单 | 数量 | 口径 | Key |
| --- | --- | --- | --- |
| 赛季主榜 | 每座赛季无限塔 12 个（单人 3 + 组队 3×3） | 赛季 × 塔 × 难度档 × 人数；收录该赛季该塔所有无限塔 Run，按归一化有效层数排序 | `lb:{season}:{tower}:{mode}:{size}:{tier}` |
| 每周 ranked 巅峰榜 | 每座塔每周 12 个 | 赛季 × 周 × 塔 × 难度档 × 人数；只收录 `mode=RANKED_WEEKLY` 且匹配本周 `ranked_seed` 的 Run | `lb:ranked:{season}:{week}:{tower}:{mode}:{size}:{tier}` |

- **不做种子分组**：主榜不按 `run_seed`/布局版本拆榜；`run_seed` 只用于复现、审计与周榜校验，**不进入任何分榜键**。
- 主榜是“赛季累计”榜；周榜是“单周巅峰”榜，二者独立展示、独立归档，不互相覆盖。
- 如需“全组队”总览，由三个分榜前端聚合展示，不新增混合榜。

**成员口径**：

| 模式 | ZSET member | 说明 |
| --- | --- | --- |
| SOLO | `steam_id` | 每人一行 |
| COOP | `team_key = SHA-256(sorted(steam_ids).join(","))` 取前 16 字节（hex） | 固定阵容一行；换人即新队，避免同一玩家出现在大量队伍行 |

**归一化规则（主榜与周榜共用）**：

```
delta              = clamp(0.04×affix_count + 0.06×layout_penalty + 0.05×(elite_ratio-1), -0.10, +0.10)
effective_floor    = floor_reached × (1 + delta)
normalized_elapsed = elapsed_ms / (1 + delta)
```

- `layout_difficulty_index = 1 + delta`，范围 0.90–1.10；由 DS 上报，8005 按 `difficulty_normalization_table_version` 重算校验。
- **D-16 已确认**：`effective_floor` 只用于主榜/周榜排序与展示；`floor_reached`、**结算档位（按原始层数）**、掉落、成就全部使用原始值。
- **D-15 已确认**：对外公示归一化公式的三项输入与 ±10% 钳制，但**不公示布局惩罚权重**；内部权重只在服务端配置。
- 展示层同时给出“实际层数 / 有效层数”，避免玩家误解；有效层数保留 2 位小数。

**分数编码**（Redis ZSET，double 安全范围）：

```
score = round(effective_floor × 1000) × 1,000,000 + (999,999 - min(normalized_elapsed_ms, 999,999))
```

- 有效层数优先（精确到 0.001 层）；同有效层数按归一化用时短者优先；
- `effective_floor` 上限 11 万层时，`score < 1.1e14`，远小于 2^53，无精度问题；
- 完全同分时，MySQL 以 `achieved_at` 升序做最终裁决；Redis 仅用于快速 Top N；
- 只允许“更好”覆盖：新分数必须严格大于旧分数；
- 榜单记录保存 `run_seed`/`ranked_seed`/`layout_difficulty_index`/`effective_floor`/`floor_reached`，便于展示、复现与申诉。

**每周 ranked seed 轮换**：

| 项 | 规则 |
| --- | --- |
| 周标识 | `ranked_week = YYYY-Www`（ISO 周，UTC） |
| 种子 | `ranked_seed = H(season_tower_seed + "#ranked#" + ranked_week + "#" + content_version + "#" + module_pool_version)` |
| 唯一性（D-15） | **每座赛季无限塔每周只发布 1 个 `ranked_seed`**；同周内所有难度档/人数共用，不按 `tier`/`party_size`/`run_id` 分裂 |
| 公示（D-15） | 公示上述种子公式、`ranked_week`、`content_version`/`module_pool_version` 输入；**不公示布局惩罚权重**，也不公示归一化内部权重表 |
| 生效 | **周一 00:00 UTC** 切换（**D-10 已确认**）；切换瞬间旧周停止新开局，新周启用新种子；**全球同一时刻换图**，客户端/网页只把该时刻换算成玩家本地时区展示，不做分时区切换 |
| 周内 | 全服同周同图；同一队伍可重复挑战，布局不变，取最好成绩 |
| 内容冻结 | 周内冻结 `content_version`/`module_pool_version`/`difficulty_table_version`；**D-08 已确认**：紧急热修则本周作废、标记“无奖励”，不补发、不换 `ranked_seed`、不顺延 |
| 校验 | DS RunConfig 必须携带 `ranked_week/ranked_seed`；DS 上报的 `layout_digest` 必须等于该种子 golden；8008 抽样复核 |
| 排名与结算（D-16） | 周榜排名用 `effective_floor`；**结算档位/奖励按原始 `floor_reached`**；两者分离，不得用有效层数改结算 |
| 旧榜冻结 | 周一 00:00 UTC 停止写入；允许截止前已开始的 Run 在 30 分钟宽限内结算；随后 Redis 只读并归档，键保留 30 天 |
| 主榜影响 | 周切换不重置主榜；周榜成绩同时按归一化规则计入主榜 |

**8005 一致性确认（D-15/D-16）**：

- 轮换：8005 每周只读取/发布 1 个 `ranked_seed`，不按难度档或人数派生多个种子；旧周冻结与新周空榜按上表执行。
- 排名：主榜/周榜的 `score` 与展示使用 `effective_floor`/`normalized_elapsed_ms`。
- 结算：奖励档位、赛季积分、成就与掉落全部按原始 `floor_reached`/`tier`；8005 不得用 `effective_floor` 改写结算档位。
- 审计：8005 保留原始层数与有效层数两列；差异超过 ±10% 或归一化输入异常时，交 8008 复核。

**读取**：

- Top 100：`ZREVRANGE`；
- 自己附近：`ZREVRANK` + 窗口；
- 好友榜：8007 取好友列表后过滤，不在 Redis 建好友榜；
- 响应 P99 ≤ 50ms；热点榜单本地缓存 5s。

**Steam 排行榜**：

- **只同步单人赛季主榜**（每座塔各一条 Steam Leaderboard）。Steam Leaderboard 的模型是“每个用户一个分数”，无法表达队伍；强行同步会造成队长独占或重复。
- 周榜默认不同步 Steam；如需曝光，只展示“本周最佳有效层数”，不写入 Steam 永久榜。
- 组队榜只在游戏内展示；如需 Steam 曝光，可把每名成员的“个人最高层”同步到单人榜，但这会与单人榜口径混淆，默认不做。
- Steam 同步失败不回滚游戏内榜；由 8005 重试并记录。

**赛季结束**：

- 冻结：停止新 Run 与周榜轮换，主榜/周榜均只读；
- 归档：主榜 Top 1000 + 所有有成绩的玩家写入 `season_leaderboard_archive`；周榜按周写入 `season_ranked_weekly_archive`；
- 发奖：按归档快照发放，不在线玩家走邮件；
- 清理：Redis 榜单键 TTL 30 天，之后只能查归档。

### 4.7 赛季生命周期与无限塔开关

| 阶段 | 无限塔行为 | 榜单行为 |
| --- | --- | --- |
| 预热 | 可见、可查看规则、不可开局 | 主榜/周榜空榜，展示规则与本周种子标识（不下发种子） |
| 赛季进行中 | 普通无限塔可开局，`season_id + tower_id + tier + run_seed` 锁定在 Run | 主榜实时更新 |
| 周榜进行中 | 每周一 00:00 UTC 切换 `ranked_week/ranked_seed`；**每塔每周仅 1 个种子**，所有难度档/人数共用；`mode=RANKED_WEEKLY` 只能使用本周种子 | 周榜实时更新；旧周榜只读 |
| 周榜冻结 | 周一 00:00 UTC 停止新周榜 Run；截止前已开始的 Run 允许 30 分钟宽限结算 | 周榜只读，归档本周 Top N；下周新 key 从空开始 |
| 周榜结算 | 排名按 `effective_floor`；**奖励档位/积分按原始 `floor_reached`**（D-16） | 归档同时保留原始层数与有效层数 |
| 赛季冻结 | 停止新 Run；已在 Run 中允许最多 30 分钟完成 | 主榜/周榜均只读，最终排名快照 |
| 归档 | 塔入口关闭；内容包保留 | 写主榜/周榜归档表，发奖 |

规则：

- Run 创建时记录 `season_id`；结算时 8005 只接受与当前赛季一致的 Run（冻结期接受“结束前创建”的 Run）；
- 周榜 Run 额外记录 `ranked_week`/`ranked_seed`；结算时二者必须与 Run 创建时一致，且 `layout_digest` 必须匹配该 seed 的 golden，否则拒绝上榜；
- **D-15 已确认**：每塔每周只发布 1 个 `ranked_seed`，禁止按 tier/party_size 派生多个种子；公示种子公式与周标识，不公示布局惩罚权重；
- **D-16 已确认**：周榜/主榜排名可用 `effective_floor`，但奖励档位、赛季积分、成就与掉落按原始 `floor_reached` 结算，不得用有效层数改档；
- 赛季切换时，旧 Run 不允许写入新赛季榜；
- 赛季内容版本（`content_version`、`mapgen_version`、`module_pool_version`、`difficulty_table_version`、`loot_snapshot_sha`）随 Run 冻结，不因热修改变；**D-07 已确认**：热修不触发主榜重置、不重算旧 Run 成绩；
- 周榜周内冻结内容与模块库版本；**D-08 已确认**：紧急热修导致本周无法继续时，**当周周榜作废并标记“无奖励”，不补发、不换 `ranked_seed`、不顺延**；
- 若赛季中必须热修难度，采用“新版本只影响新 Run”，旧 Run 继续用旧版本，主榜记录版本号并在前端标注；不做种子分榜。具体处置见运营日历 §2.3（D-07/D-08）。

### 4.8 反作弊口径（无限塔）

| 检测 | 规则 | 动作 |
| --- | --- | --- |
| 最短通关时间 | 低于 §4.4 下限 | 结果标记 `QUARANTINED`，不上榜，人工复核 |
| DPS/承伤异常 | 超出同层同难度 P99.9 的 N 倍 | 采样上报 8008，累计触发隔离 |
| 层数跃迁 | 单次 Run 层数增长超过理论上限 | 直接隔离 |
| 掉落异常 | 8004 校验拒绝率 > 阈值 | 隔离 + 审计 DS/版本 |
| 周榜布局不匹配 | `layout_digest` ≠ 本周 `ranked_seed` golden | 拒绝周榜上榜；标记异常 Run，人工复核 |
| 跨周/迟到提交 | `ranked_week` 非当前周，或超过 30 分钟宽限 | 拒绝周榜写入；成绩只进主榜（若合法） |
| 归一化输入异常 | 词缀/布局惩罚/精英比例缺失或越界 | 按默认值重算并标记；异常比例高则隔离 |
| 重连滥用 | 短时间频繁掉线重连 | 观察名单，不直接封禁 |
| 客户端完整性 | EAC/VAC 未通过 | 禁止进入排名模式（非排名可玩） |
| 多人共号/代打 | 设备/IP/行为聚类 | 人工审核，确认后处罚 |

---

## 5. 与 8003、8004、8006 的接口关系（问题 5）

### 5.1 TowerClimb 8003

**定位**：塔内容目录 + 玩家进度 + 队伍/会话/运行编排 + 结算编排。它是 Run 状态的唯一所有者，也是 DS 的控制面。

| 接口组 | 代表 RPC | 调用方 | 说明 |
| --- | --- | --- | --- |
| 塔目录 | `ListTowers`、`GetTowerDetail` | 客户端（经网关） | 返回 32 座塔、层数、解锁、赛季标记 |
| 进度 | `GetTowerProgressV2(steam_id, tower_id)` | 客户端 | 每塔独立进度 |
| 队伍 | `CreateParty`、`Invite`、`Join`、`Leave`、`Kick`、`SetReady`、`TransferLeader`、`Dissolve` | 客户端 | 1–4 人；Redis 热状态 |
| 匹配 | `EnqueueCasual`、`CancelQueue`（可选） | 客户端 | 仅非排名主线；排名不开放随机补位 |
| 运行 | `StartRun`、`GetRunState`、`ResumeRun`、`AbandonRun`、`GetJoinTicket` | 客户端 | 服务端生成 `run_id`/种子 |
| DS 控制 | `RegisterDedicatedServer`、`Heartbeat`、`GetRunConfig`、`ReportFloorCheckpoint`、`SubmitRunResult` | DS | mTLS + server token；独立 service，便于限流 |
| 层参数 | `GetFloorParams(run_id/tower_id, floor, tier, party_size)` | DS | 只返回难度/怪物池/机制预算，不返回布局或种子 |

**不做**：不存道具、不发奖、不写榜单、不做战斗计算。

### 5.2 ItemService 8004

**定位**：游戏内道具实例、背包/装备、邮件与流水的唯一写入方；掉落表与个人快照的唯一所有者；运行结算的入库执行者。**不承载外观**（外观归 8006）。

**覆盖物品**：塔之石、塔之石碎片、消耗品、塔门碎片、邮件附件与道具流水；全部绑定，详见 §3.8.2。

| 接口组 | 代表 RPC | 调用方 | 说明 |
| --- | --- | --- | --- |
| 背包 | `GetInventory`、`GetItemInstance` | 客户端（经网关） | 分页、筛选 |
| 装备 | `EquipItem`、`UnequipItem`、`GetLoadout` | 客户端/8003 | 8003 聚合角色战力时读取 |
| 成长材料 | `UseItem`（含塔之石/碎片合成） | 客户端（经网关） | 服务端扣减；塔之石消耗规则由 8003 配置校验 |
| 塔门碎片 | `GetTowerGateStatus`、`UnlockTowerGate` | 客户端（经网关） | 唯一键 `(steam_id, tower_id, gate_id)`；开门结果写 `tower_gate_unlock` |
| 掉落快照 | `GetLootSnapshot(season_id, tower_id, content_version)` / `GetLootSnapshot(run_id, steam_id)` | 8003 / DS | 个人掉落快照：按玩家视角返回掉落组与保底 |
| 结算入库 | `CommitRunDrops(run_id, run_seed, snapshot_sha, checkpoints, pickup_events, result_sig)` | 8003 | 校验 `owner_steam_id` + 派生/可能集合/上限 + 幂等 |
| 邮件 | `GetMailbox`、`ClaimMail`、`RevokeMail` | 客户端/运营 | 附件 30 天过期；领取幂等；背包满不部分领取 |
| 回滚/补偿 | `RollbackRunDrops(run_id, reason)`、`GrantByMail` | 8003/运营 | 仅异常与补偿 |
| 道具流水 | `GetItemLedger(steam_id, cursor)` | 客户端/运营 | 审计与客服 |

**不做**：不知道 DS 地址、不持有运行状态、不计算层进度、不写榜单、**不发放外观**、不调用 Steam Inventory。

**身份状态（已确认）**：8004 = `ItemService`；原 `SkillResonanceService` 的共鸣职责已并入 8002，`player_resonance` 表结构不变、访问方改为 8002；端口 8004 不变。详见《V2 服务边界文档》D-V2-8004 与 M-V2-01–05。

### 5.3 调用矩阵

| 调用方 → 被调方 | 8003 | 8004 | 8005 | 8006 | 8008 | DS |
| --- | --- | --- | --- | --- | --- | --- |
| 8003 | — | 快照/结算入库/邮件 | 提交结果/查榜 | 外观掉落发放 | 开局校验/结果审计 | RunConfig/票据 |
| 8004 | 无（被动） | — | 无 | **禁止**（外观与道具不互调） | 可选上报异常 | 只读快照 |
| 8005 | 无（被动） | 无 | — | 无 | 上榜资格 | 无 |
| 8006 | 无（被动） | **禁止** | 无 | — | 无 | 无 |
| 8008 | 无（被动） | 无 | 无 | 无 | — | 遥测 |
| DS | 控制面 | 快照（只读） | 无 | 无（外观不直发） | 异步遥测 | — |

**禁止**：8004 → 8003 同步回调；8005 → 8003 写进度；DS 直写 MySQL；客户端直连 8004 做结算；8004 与 8006 互相写对方的物品；DS 直接调用 Steam Inventory。

### 5.4 关键时序：开局到结算

```mermaid
sequenceDiagram
    participant C as 客户端
    participant TC as 8003
    participant IT as 8004
    participant SE as 8005
    participant CO as 8006
    participant AC as 8008
    participant AL as DS Allocator
    participant DS as DS

    C->>TC: StartRun
    TC->>SE: 校验赛季塔/档位
    TC->>AC: 成员资格
    TC->>IT: GetLootSnapshot
    IT-->>TC: snapshot_sha
    TC->>AL: Allocate(run_id)
    AL-->>TC: ds_id + address
    TC->>DS: GetRunConfig（DS 启动后）
    DS->>IT: GetLootSnapshot(snapshot_sha)
    TC-->>C: JoinTicket
    C->>DS: 连接
    loop 每层
        DS->>TC: ReportFloorCheckpoint
        TC->>TC: 更新进度
    end
    DS->>TC: SubmitRunResult(签名)
    TC->>IT: CommitRunDrops（个人掉落逐人入库）
    IT-->>TC: granted
    TC->>CO: GrantCosmetic（外观掉落，幂等）
    CO-->>TC: granted / duplicate
    TC->>SE: SubmitRunResult
    SE->>AC: CheckEligibility
    AC-->>SE: ELIGIBLE
    SE->>SE: 写榜/赛季最佳
    TC-->>C: 结算完成
```

> 外观不入 8004：`CommitRunDrops` 只处理游戏内道具（塔之石/碎片/消耗品/塔门碎片）；外观由 8006 调 Steam Inventory 发放，失败进 outbox 重试，不阻塞结算与上榜。

### 5.5 幂等、超时与错误码

| 接口 | 幂等键 | 超时 | 重试 | 失败语义 |
| --- | --- | --- | --- | --- |
| `StartRun` | `(party_id, client_request_id)` | 5s | 不自动重试 | 返回明确原因；不产生半开 Run |
| `Allocate` | `run_id` | 3s | 2 次 | Run FAILED |
| `GetRunConfig` | `run_id + ds_id` | 2s | 3 次 | DS 启动失败，回收实例 |
| `ReportFloorCheckpoint` | `(run_id, floor_index)` | 1s | 3 次（异步） | 进 outbox；不阻塞战斗 |
| `SubmitRunResult` | `run_id` | 5s | 3 次 | 进 outbox；不重复发奖 |
| `CommitRunDrops` | `run_id`（批次）+ `(run_id, drop_uid)`（道具） | 5s | 3 次 | 进 outbox；道具延迟到账 |
| `ClaimMail` | `(mail_id, steam_id)` | 3s | 3 次 | 全有或全无；背包满保持未领取 |
| `GrantByMail` | `(operator_id, idempotency_key)` | 3s | 3 次 | 不重复建邮件 |
| `UnlockTowerGate` | `(steam_id, tower_id, gate_id)` | 3s | 3 次 | 已开启返回 `GATE_ALREADY_UNLOCKED` |
| `GrantCosmetic`（8006） | `(run_id, drop_uid)` | 5s | 3 次（Steam 失败进 outbox） | 以 Steam Inventory 结果为准；重复调用返回首次结果 |
| `ApplyRefund`（8006） | `(steam_id, external_ref)` | 5s | 3 次 | 幂等置 `REVOKED`；不改战力/榜单 |
| `SubmitRunResult`（8005） | `run_id` | 3s | 3 次 | 榜单延迟；不回滚进度 |
| `CheckEligibility` | `steam_id + run_id` | 200ms | 1 次 | fail-closed，排队重试 |

**建议错误码段**（具体数值由 `ErrorCode` 统一分配）：

| 段 | 含义 | 示例 |
| --- | --- | --- |
| 2xxx | 队伍/会话 | `PARTY_FULL`、`PARTY_NOT_READY`、`ALREADY_IN_RUN` |
| 3xxx | 运行/票据 | `RUN_NOT_FOUND`、`TICKET_EXPIRED`、`ROSTER_MISMATCH` |
| 4xxx | 内容/赛季 | `TOWER_LOCKED`、`SEASON_INACTIVE`、`TIER_NOT_AVAILABLE` |
| 5xxx | 结算/道具 | `RESULT_SIG_INVALID`、`DROP_REPLAY_MISMATCH`、`DUPLICATE_SETTLE` |
| 6xxx | 反作弊 | `NOT_ELIGIBLE`、`BANNED` |

### 5.6 数据所有权

| 数据 | 唯一写入方 | 只读方 |
| --- | --- | --- |
| `tower_definition` / `tower_branch` / `season_tower` | 8003（目录）/ 8005（赛季绑定） | 全服务 |
| `party` / `party_member` | 8003 | 8005（只读阵容） |
| `tower_run` / `run_member` / `run_floor_checkpoint` | 8003 | 8004/8005/8008 |
| `player_tower_progress_v2` | 8003 | 8001/8005 |
| `item_instance` / `item_ledger` / `item_drop_snapshot` | 8004 | 8003（只读快照）/8008（审计） |
| `item_mail` / `mail_attachment` / `tower_gate_unlock` | 8004 | 8008（审计） |
| `cosmetic_inventory` / `cosmetic_grant` / `market_reconciliation` | 8006 | 8008（审计） |
| `season_floor_record` / `season_leaderboard_archive` | 8005 | 8003/8008/8007 |
| `season_ranked_weekly_record` / `season_ranked_weekly_archive` | 8005 | 8003/8008/8007 |
| `violation_records` / `player_anti_cheat_status` | 8008 | 8003/8005/8007 |

### 5.7 Cosmetic 8006（原 TradingService）

**身份变更**：8006 从 `TradingService`（自由交易/挂单/成交）改为 **`CosmeticService`：Steam 外观库存与市场**；端口 8006 不变；不做玩家间交易。决策编号 **D-V2-8006**（详见《V2 服务边界文档》§2.2）。

| 接口组 | 代表 RPC | 调用方 | 说明 |
| --- | --- | --- | --- |
| 外观目录 | `GetCosmeticCatalog(content_version)` | 客户端/8003 | 只读静态定义（`cosmetic_id`、`itemdefid`、套装、稀有度、是否可交易） |
| 玩家外观 | `GetCosmeticInventory(steam_id)` | 客户端 | 返回本地镜像 + 最后同步时间；冲突以 Steam 为准 |
| 外观发放 | `GrantCosmetic(steam_id, cosmetic_id, run_id, drop_uid)` | 8003 | 幂等；调 Steam Inventory 后写 `cosmetic_grant` |
| 外观撤销 | `RevokeCosmetic(steam_id, grant_id, reason)` | 8003/运营 | 退款/异常；幂等；已装备不回滚表现 |
| 对账 | `SyncInventory(steam_id)` / 定时批量 | 8006 内部/运营 | 更新 `cosmetic_inventory`；差异告警 |
| 市场结算 | `ReconcileMarket(steam_id, window)` | 运营/对账任务 | **不撮合、不定价**；只同步 Steam 侧转移结果 |
| 退款同步 | `ApplyRefund(steam_id, external_ref)` | Steam 回调/对账 | 幂等置 `REVOKED`；写审计 |

**边界**：

- 8006 是**唯一**调用 Steam Inventory/MicroTxn 的服务；DS、8003、8004 均不直连 Steamworks 库存接口（8007 只做登录/好友/Lobby/成就）。
- 8006 不写 `item_instance`、不发游戏内道具；外观补偿若需要游戏内道具，由 8003 转 8004 `GrantByMail`。
- 8006 的本地表是镜像与审计，不是权威；Steam 与本地冲突时以 Steam 为准并告警。
- 市场成交无逐笔游戏侧事件：8006 **不承诺实时性**，客服争议以 Steam 记录为准。

**不做**：玩家间交易、挂单/撮合/拍卖行、游戏内定价、跨区交易、RMT 通道。详见 §3.8.5。

### 5.8 举报、拉黑与匹配冷却（8008 / 8003 / 8007）

**定位**：8008 承接**受理、证据归档、自动判定与处罚建议**；8003 承接**拉黑名单与匹配冷却的执行**（入队/邀请/开局时校验）；8007 只做 Steam 社交展示，不代玩家提交 Steam 举报。

| 事项 | 归属 | 说明 |
| --- | --- | --- |
| 举报入口 | 客户端 → 8008 `SubmitReport` | 三个入口（结算界面、玩家列表、Steam 资料页）走同一 RPC，只传 `target_steam_id`、`category`、`source_ui`、`run_id`/上下文 |
| 四类受理 | 8008 | `CHEATING`（作弊）、`GRIEFING`（恶意挂机/破坏）、`HARASSMENT`（辱骂骚扰）、`MALICIOUS_GROUPING`（恶意组队） |
| 证据 | 8008 | 取 **DS 事件流 + `combat_digest` + 战斗日志**；不要求玩家录像；按 `run_id` 关联，保留 90 天；举报人不可见、不可改证据 |
| 自动处罚 | 8008 判定 → 写 `matchmaking_restriction` | **仅**确认的挂机与掉线滥用 → 临时匹配冷却；作弊与辱骂转人工或 Steam，不自动封禁 |
| 申诉 | 8008 | 处罚后 7 天内可提交一次；人工复核；期间冷却不延长 |
| 拉黑名单 | **8003** `player_blocklist` | 匹配/邀请权威；8008 只读用于举报关联；8007 只读用于展示；**不改 Steam 好友关系** |
| 拉黑效果 | 8003 + 客户端 | 不再同队匹配、不可被邀请、屏蔽标记表情；不阻断 Steam 私聊/好友 |
| Steam 举报 | 客户端唤起 Overlay / Steam 资料页 | 8007 不代提交；8008 只记录站内举报，不感知 Valve 处理结果 |

**新增 RPC 方案**：

| 服务 | RPC | 用途 |
| --- | --- | --- |
| 8008 | `SubmitReport` | 统一受理；幂等键 `(reporter, target, run_id, category)`；每目标每日限 3 次 |
| 8008 | `GetReportStatus` | 举报人查询处理状态（匿名化，不暴露被举报人处罚细节） |
| 8008 | `SubmitAppeal` | 7 天内申诉一次 |
| 8008 | `AntiCheatAdminService`（管理面）：`UpdateReportTicketStatus` / `ApplyPunishment` | **运营后台专用**：改举报工单状态、施加处罚（警告/匹配冷却/封禁）；`x-admin-token` + IP 白名单双条件；幂等键必填；8008 只写处罚事实，8003/8005/8007 只读。详见 V2 服务边界 §2.5 与《AntiCheatService 8008 契约核对清单》 |
| 8003 | `BlockPlayer` / `UnblockPlayer` / `GetBlocklist` | 拉黑增删查；上限 200；双方不可同队匹配 |

**边界与冲突**：

- 8008 不写匹配队列、不改 Party/Run 状态；8003 不做举报判定、不自动封禁。
- 匹配冷却存 `matchmaking_restriction`（MySQL 持久 + Redis TTL 镜像），由 8008 写入、8003 只读；不在 8003 内产生。
- 8008 仍不进入战斗热路径；举报与证据全部异步，DS 只持续上报既有遥测。
- 端口不变：8008 新增 RPC 不新增进程；8003 的 `BlockPlayer` 与匹配共用 8003 端口。

---

## 6. proto / schema 变更清单与迁移顺序（问题 4）

> 本节只给方案，**不修改任何契约文件**。所有变更以“加法优先、旧字段保留、版本并存”为原则。

### 6.1 原则

| # | 原则 | 说明 |
| --- | --- | --- |
| P-1 | 加法优先 | 只加字段/消息/RPC；不改既有字段编号与语义 |
| P-2 | 新服务独立文件 | `session.proto`、`item.proto` 新增；旧客户端不受影响 |
| P-3 | 语义变更用新 RPC | 例如 `GetTowerProgressV2`，旧 `GetTowerProgress` 保留至少一个赛季 |
| P-4 | 表结构只增不改 | 不改 `player_tower_progress` 主键；新建 v2 表并双写 |
| P-5 | 版本随 Run 冻结 | `content_version`/`mapgen_version`/`module_pool_version`/`difficulty_table_version`/`difficulty_normalization_table_version`/`loot_snapshot_sha`/`run_seed`/`ranked_week`/`ranked_seed` |
| P-6 | 先影子后生效 | 掉落校验、榜单写入先 shadow，再切主 |

### 6.2 proto 变更清单

| 文件 | 变更 | 内容 | 兼容性 |
| --- | --- | --- | --- |
| `session.proto`（新增） | 新 service `PartyService` | 队伍 CRUD/准备/邀请/转移队长/解散 | 全新，无兼容问题 |
| `session.proto`（新增） | 新 service `RunControlService` | DS 注册/心跳/RunConfig/检查点/提交结果；RunConfig 含 `run_seed`/`ranked_week`/`ranked_seed`/`module_pool_version`/`difficulty_normalization_table_version`/`skill_config_version`/`resonance_config_version`/`combo_config_version`/`combat_rules_version` | 仅 DS 使用，mTLS |
| `tower_climb.proto` | 扩展 `TowerClimbService` | `ListTowers`、`GetTowerDetail`、`GetTowerProgressV2`、`GetFloorParams`、`StartRankedRun` | 加法 |
| `tower_climb.proto` | 扩展 `GetTowerProgressRequest` | `tower_id`（默认空=旧主线） | 加法 |
| `tower_climb.proto` | 扩展 `GenerateFloorRequest/Response` | 请求加 `tower_id/run_id/branch_id/party_size/difficulty_tier`；响应加 `content_version/difficulty_params/monster_pool`；**不返回 `run_seed/ranked_seed/floor_seed`** | 加法；旧字段保留，语义降级为“参数回执” |
| `tower_climb.proto` | 扩展 `CompleteFloorRequest` | `run_id`、`party_size`、`tier`、`elapsed_ms`、`layout_digest`、`layout_difficulty_index`、`combat_digest`、`combo_summary`、`resource_snapshot`、顶层 `ranked_week`/`ranked_seed` | 加法；旧客户端仍可用 |
| `season.proto` | 扩展 | `GetSeasonTowers`、`RegisterSeasonTower`、`GetLeaderboardV2`（`season_id/mode/party_size/tier/board_type/week/page`）、`SubmitRunResult`（含 `run_seed`/`ranked_week`/`ranked_seed`/`layout_difficulty_index`） | 加法；`board_type` 区分主榜/周榜 |
| `season.proto` | 扩展 `LeaderboardEntry` | `party_size`、`difficulty_tier`、`floor_reached`、`effective_floor`、`elapsed_ms`、`normalized_elapsed_ms`、`layout_difficulty_index`、`roster`、`run_id`、`ranked_week`、`content_version` | 加法；不含 `run_seed`/`ranked_seed`，种子只存服务端/审计 |
| `item.proto`（新增） | 新 service `ItemService`（游戏内道具，不含外观） | `GetInventory`、`GetItemInstance`、`GetLoadout`、`EquipItem`、`UnequipItem`、`UseItem`、`GetTowerGateStatus`、`UnlockTowerGate`、`GetLootSnapshot`、`CommitRunDrops`、`RollbackRunDrops`、`GetMailbox`、`ClaimMail`、`GrantByMail`、`RevokeMail`、`GetItemLedger` | 全新；8004 已确认改名 ItemService（D-V2-8004），端口不变 |
| `item.proto` | 掉落快照/结算改个人口径 | `LootSnapshotRequest` 加 `run_id`/`steam_id`/`loot_scope`；`PickupEvent` 加 `owner_steam_id`；`ItemStack` 加 `bound`/`loot_scope`/`gate_id` | 加法；`loot_scope=TEAM` 兼容旧全队口径 |
| `item.proto` | **P-14 档位规则** | `LootEntry` 加 `tier`（BLUE/PURPLE/GOLD/RED）、`whole_stone_rate_bp`（300/120/0/0）、`whole_stone_allowed`、`pity_pool`、`pity_threshold`；`LootSnapshotResponse` 加 `tier_rules[]`；`CommitDropsResponse` 加 `rejection_reasons[].rule=WHOLE_STONE_FORBIDDEN` | 加法；金/红 `whole_stone_allowed=false` 为硬约束 |
| `item.proto` | 邮件与塔门碎片 | `Mail`/`MailAttachment`（`expire_at` 30 天）、`TowerGateShard`（唯一 `steam_id+tower_id+gate_id`）、`UnlockTowerGate` | 加法 |
| `cosmetic.proto`（新增，替代 `trading.proto`） | 新 service `CosmeticService` | `GetCosmeticCatalog`、`GetCosmeticInventory`、`GrantCosmetic`、`RevokeCosmetic`、`SyncInventory`、`ReconcileMarket`、`ApplyRefund` | 全新；8006 由 Trading 改为外观库存与市场（D-V2-8006），端口不变 |
| `trading.proto` | **已删除（交易能力 V2 不做）** | 不再提供挂单/成交/玩家交易 RPC；文件与 `Server/Services/Trading/` 一并下线 | 不设兼容窗口、不保留 RPC 别名 |
| `skill_system.proto` | 扩展 8002 技能/共鸣/组合技/战斗规则 | `GetSkillConfig`、`GetResonanceConfig`、`GetComboConfig`、`GetCombatRules`、`ValidateLoadout`、`ResolveCombatSettlement`；旧共鸣 RPC 保留兼容窗口 | 加法；8002 成为配置与赛后结算权威 |
| `anti_cheat.proto` | 扩展 | `ReportRunSummary`、`CheckRunEligibility`、`ReportCombatMetrics`、`CombatReplay`（含 `combat_digest`/`combo_summary`/`events[]`） | 加法；仅 DS/8003 上报 |
| `tower_climb.proto` | 塔前匹配（8003 内新 service） | `MatchmakingService`：`CreateMatchTicket`、`CancelMatchTicket`、`GetMatchStatus`、`RespondMatchFound`；`MatchTicket{party_id, leader_steam_id, tower_id, mode, tier, party_size, start_floor, state, lease_expires_at}` | 同 8003 进程/端口；`MatchmakingService` 与 `TowerClimbService` 同进程同端口 8003；无限塔与 DLC 塔不入队 |
| `tower_climb.proto` | 拉黑名单（8003） | `BlockPlayer`、`UnblockPlayer`、`GetBlocklist`；`BlockEntry{target_steam_id, created_at, source}` | 加法；上限 200 |
| `tower_climb.proto` | 匹配结果下发 | `MatchFound{run_id, join_ticket, roster_hash, matched_at}` | 加法 |
| `anti_cheat.proto` | 举报受理 | `SubmitReport{reporter_steam_id, target_steam_id, category, source_ui, run_id, floor_index, note}`、`GetReportStatus`、`SubmitAppeal` | 加法；证据服务端取，不接受客户端录像/文件 |
| `anti_cheat.proto` | 匹配冷却 | `MatchmakingRestriction{steam_id, reason, expires_at, source_report_id}` | 加法；8008 写、8003 只读 |
| `item.proto` | 三类材料 | `ItemType` 加 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL`；`ItemStack` 加 `container`/`expires_at`/`season_id`；`GetInventoryRequest` 加 `category`/`container`；新增 `ConsumeItems`（批量原子扣减） | 加枚举 + 加字段 + 加 RPC |
| `item.proto` | 秘典每层上限 | `LootEntry` 加 `floor_cap`；`CommitDropsRequest` 按 `floor_index + floor_cap` 校验 | 加法；`floor_cap=1` |
| `steam.proto` | 可选扩展 | `CreateLobbyTicket`/`GetFriends`（如果 8007 代建 Lobby） | 加法，可延后 |

**关键 IDL 示意**（仅示意，不落盘）：

```protobuf
// session.proto（新增，示意）
service PartyService {
  rpc CreateParty (CreatePartyRequest) returns (CreatePartyResponse);
  rpc JoinParty   (JoinPartyRequest)   returns (JoinPartyResponse);
  rpc SetReady    (SetReadyRequest)    returns (SetReadyResponse);
  rpc LeaveParty  (LeavePartyRequest)  returns (LeavePartyResponse);
  rpc GetParty    (GetPartyRequest)    returns (GetPartyResponse);
}

service RunControlService {
  rpc RegisterDedicatedServer (RegisterDsRequest) returns (RegisterDsResponse);
  rpc Heartbeat               (HeartbeatRequest)  returns (HeartbeatResponse);
  rpc GetRunConfig            (GetRunConfigRequest) returns (GetRunConfigResponse);
  rpc ReportFloorCheckpoint   (FloorCheckpointRequest) returns (FloorCheckpointResponse);
  rpc SubmitRunResult         (RunResultRequest) returns (RunResultResponse);
}
```

```protobuf
// skill_system.proto（扩展，示意）
service SkillSystemService {
  rpc GetSkillConfig       (SkillConfigRequest)     returns (SkillConfigResponse);
  rpc GetResonanceConfig   (ResonanceConfigRequest) returns (ResonanceConfigResponse);
  rpc GetComboConfig       (ComboConfigRequest)     returns (ComboConfigResponse);
  rpc GetCombatRules       (CombatRulesRequest)     returns (CombatRulesResponse);
  rpc ValidateLoadout      (LoadoutValidateRequest) returns (LoadoutValidateResponse);
  rpc ResolveCombatSettlement (CombatSettlementRequest) returns (CombatSettlementResponse);
}
```

```protobuf
// item.proto（新增，示意；游戏内道具，不含外观）
service ItemService {
  rpc GetInventory      (GetInventoryRequest)      returns (GetInventoryResponse);
  rpc GetItemInstance   (GetItemInstanceRequest)   returns (GetItemInstanceResponse);
  rpc GetLoadout        (GetLoadoutRequest)        returns (GetLoadoutResponse);
  rpc EquipItem         (EquipItemRequest)         returns (EquipItemResponse);
  rpc UnequipItem       (UnequipItemRequest)       returns (UnequipItemResponse);
  rpc UseItem           (UseItemRequest)           returns (UseItemResponse);
  rpc GetTowerGateStatus(GetTowerGateStatusRequest) returns (GetTowerGateStatusResponse);
  rpc UnlockTowerGate   (UnlockTowerGateRequest)   returns (UnlockTowerGateResponse);
  rpc GetLootSnapshot   (LootSnapshotRequest)      returns (LootSnapshotResponse);
  rpc CommitRunDrops    (CommitDropsRequest)       returns (CommitDropsResponse);
  rpc RollbackRunDrops  (RollbackDropsRequest)     returns (RollbackDropsResponse);
  rpc GetMailbox        (GetMailboxRequest)        returns (GetMailboxResponse);
  rpc ClaimMail         (ClaimMailRequest)         returns (ClaimMailResponse);
  rpc GrantByMail       (GrantByMailRequest)       returns (GrantByMailResponse);
  rpc RevokeMail        (RevokeMailRequest)        returns (RevokeMailResponse);
  rpc GetItemLedger     (GetItemLedgerRequest)     returns (GetItemLedgerResponse);
}
```

```protobuf
// cosmetic.proto（新增，替代 trading.proto，示意）
service CosmeticService {
  rpc GetCosmeticCatalog  (CosmeticCatalogRequest)   returns (CosmeticCatalogResponse);
  rpc GetCosmeticInventory(CosmeticInventoryRequest) returns (CosmeticInventoryResponse);
  rpc GrantCosmetic       (GrantCosmeticRequest)     returns (GrantCosmeticResponse);
  rpc RevokeCosmetic      (RevokeCosmeticRequest)    returns (RevokeCosmeticResponse);
  rpc SyncInventory       (SyncInventoryRequest)     returns (SyncInventoryResponse);
  rpc ReconcileMarket     (ReconcileMarketRequest)   returns (ReconcileMarketResponse);
  rpc ApplyRefund         (ApplyRefundRequest)       returns (ApplyRefundResponse);
}
```

### 6.3 schema 变更清单

> 不改 `player_tower_progress`、`steam_leaderboards` 等既有表结构；新增表通过迁移脚本创建，旧表保留只读。

| 表 | 主键 | 关键字段 | 归属 | 用途 |
| --- | --- | --- | --- | --- |
| `tower_definition` | `tower_id` | `kind`、`floor_count`、`boss_floor`、`elite_interval`、`theme_id`、`content_version`、`unlock_tower_id`、`status` | 8003 | 32 座塔 + DLC/赛季塔目录 |
| `tower_branch` | `(tower_id, branch_id)` | `parent_floor`、`kind`、`depth_ratio`、`area_scale` | 8003 | 支线定义 |
| `season_tower` | `(season_id, tower_id)` | `mode`、`tier_mask`、`start_time`、`end_time`、`module_pool_version`、`difficulty_normalization_table_version` | 8005 | 赛季塔启用 |
| `party` | `party_id` | `leader_steam_id`、`state`、`created_at`、`updated_at` | 8003 | 队伍 |
| `party_member` | `(party_id, steam_id)` | `slot`、`state`、`joined_at` | 8003 | 队伍成员 |
| `tower_run` | `run_id` | `party_id`、`tower_id`、`season_id`、`mode`、`party_size`、`tier`、`state`、`ds_id`、`run_seed`、`ranked_week`、`ranked_seed`、`layout_difficulty_index`、`effective_floor`、`normalized_elapsed_ms`、`content_version`、`mapgen_version`、`module_pool_version`、`difficulty_table_version`、`difficulty_normalization_table_version`、`skill_config_version`、`resonance_config_version`、`combo_config_version`、`combat_rules_version`、`combat_digest`、`loot_snapshot_sha`、`started_at`、`ended_at`、`result_sig`、`fail_reason` | 8003 | 运行主表 |
| `run_member` | `(run_id, steam_id)` | `slot`、`state`、`joined_at`、`left_at`、`disconnect_at`、`reconnect_count` | 8003 | 成员快照 |
| `run_floor_checkpoint` | `(run_id, floor_index)` | `cleared_at`、`elapsed_ms`、`alive_bitmap`、`boss_killed`、`layout_digest`、`layout_difficulty_index`、`affix_count`、`layout_penalty`、`elite_ratio`、`combat_digest`、`combo_summary`、`resource_snapshot` | 8003 | 崩溃恢复/审计/归一复算/战斗回放 |
| `combat_event_log` | `(run_id, floor_index, cast_seq)` | `combat_digest`、`events_json`、`rng_commitment`、`created_at` | DS/8008 | 战斗回放与审计；只追加 |
| `run_drop_event` | `(run_id, drop_uid)` | `floor_index`、`source_uid`、`item_id`、`owner_steam_id`、`picked_at` | 8003（采集）/ 8004（读取校验） | 掉落事件 |
| `player_tower_progress_v2` | `(steam_id, tower_id)` | `current_floor`、`highest_floor`、`total_play_time`、`total_defeats`、`in_progress`、`last_save_time` | 8003 | 每塔独立进度 |
| `season_floor_record` | `(season_id, mode, party_size, tier, owner_key)` | `best_floor`、`best_effective_floor`、`best_elapsed_ms`、`best_normalized_elapsed_ms`、`best_run_id`、`best_run_seed`、`layout_difficulty_index`、`difficulty_normalization_table_version`、`roster_json`、`achieved_at`、`eligibility` | 8005 | 赛季主榜最佳 |
| `season_ranked_weekly_record` | `(season_id, ranked_week, mode, party_size, tier, owner_key)` | `best_floor`、`best_effective_floor`、`best_elapsed_ms`、`best_normalized_elapsed_ms`、`best_run_id`、`best_run_seed`、`ranked_seed`、`layout_difficulty_index`、`roster_json`、`achieved_at`、`eligibility` | 8005 | 每周巅峰榜最佳 |
| `season_leaderboard_archive` | `(season_id, mode, party_size, tier, rank)` | `owner_key`、`floor_reached`、`effective_floor`、`elapsed_ms`、`normalized_elapsed_ms`、`run_id`、`run_seed`、`layout_difficulty_index`、`roster_json` | 8005 | 赛季主榜归档 |
| `season_ranked_weekly_archive` | `(season_id, ranked_week, mode, party_size, tier, rank)` | `owner_key`、`floor_reached`、`effective_floor`、`elapsed_ms`、`normalized_elapsed_ms`、`run_id`、`run_seed`、`ranked_seed`、`layout_difficulty_index`、`roster_json` | 8005 | 周榜归档 |
| `item_drop_snapshot` | `(version, season_id, tower_id, loot_scope)` | `sha256`、`payload_json`、`tier_rule_version`、`created_at` | 8004 | 不可变掉落表快照；`PERSONAL` 快照含每人掉落组与分池保底状态 |
| `loot_tier_rule` | `(snapshot_version, tier)` | `whole_stone_rate_bp`（蓝 300/紫 120/金 0/红 0）、`whole_stone_allowed`、`pity_pool`、`pity_threshold`、`shard_item_id` | 8004 | P-14 档位规则；金/红 `whole_stone_allowed=0` 为发布硬校验 |
| `item_instance` | `instance_id` | `steam_id`、`item_id`、`item_type`（含 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL`）、`container`、`season_id`、`expires_at`、`bound`、`source`、`run_id`、`drop_uid`、`owner_steam_id`、`gate_id`、`state`、`created_at` | 8004 | 道具实例；唯一 `(run_id, drop_uid)`；塔门碎片唯一；`expires_at` 仅赛季材料非空，加索引 |
| `item_ledger` | `id` | `steam_id`、`instance_id`、`item_id`、`change_type`（含 `MAIL_EXPIRED`/`GATE_SHARD_CONVERTED`/`SEASON_MATERIAL_EXPIRED`/`MATERIAL_CONSUMED`）、`delta`、`ref`、`created_at` | 8004 | 道具流水；只追加 |
| `player_blocklist` | `(owner_steam_id, blocked_steam_id)` | `created_at`、`source`、`note` | 8003 | 拉黑名单；上限 200；匹配/邀请生效 |
| `matchmaking_restriction` | `(steam_id, restriction_id)` | `reason`（`AFK_ABUSE`/`DISCONNECT_ABUSE`）、`source_report_id`、`expires_at`、`created_at` | 8008 写 / 8003 读 | 临时匹配冷却；Redis TTL 镜像 |
| `report_ticket` | `report_id` | `reporter_steam_id`、`target_steam_id`、`category`、`source_ui`、`run_id`、`state`、`created_at`、`handled_at`、`handler` | 8008 | 举报受理主表 |
| `report_evidence` | `(report_id, seq)` | `event_window`、`combat_digest`、`floor_index`、`log_ref`、`sha256` | 8008 | 证据引用（DS 事件流/战斗日志），保留 90 天 |
| `player_breakthrough` | `(steam_id, breakthrough_point)` | `consumed_heart_core`、`state`、`created_at` | 8001 | 突破记录；必成；材料扣减在 8004 |
| `skill_variant_unlock` | `(steam_id, variant_id)` | `consumed_tome_instance_id`、`unlocked_at` | 8002 | 高级常驻变体解锁 |
| `season_material_grant` | `(season_id, steam_id)` | `granted_count`、`consumed_count`、`last_grant_at` | 8005 | 赛季材料产出/消耗对账（每赛季 20） |
| `item_mail` | `mail_id` | `steam_id`、`title_key`、`body_key`、`source`、`state`、`created_at`、`expire_at`、`claimed_at`、`operator_id` | 8004 | 邮件主体；附件 30 天过期 |
| `mail_attachment` | `(mail_id, seq)` | `item_id`、`count`、`bound`、`state`、`granted_instance_id` | 8004 | 邮件附件；领取幂等 |
| `tower_gate_unlock` | `(steam_id, tower_id, gate_id)` | `unlocked_at`、`consumed_instance_id`、`run_id` | 8004 | 塔门开启记录（与塔门碎片唯一性对应） |
| `cosmetic_catalog` | `(cosmetic_id, content_version)` | `itemdef_id`、`set_id`、`rarity`、`tradable`、`marketable`、`status` | 8006 | 外观静态目录（只读） |
| `cosmetic_inventory` | `(steam_id, cosmetic_id)` | `steam_item_id`、`state`（`OWNED`/`REVOKED`）、`grant_id`、`last_synced_at` | 8006 | Steam Inventory 本地镜像 |
| `cosmetic_grant` | `grant_id` | `steam_id`、`cosmetic_id`、`run_id`、`drop_uid`、`external_ref`、`state`、`created_at` | 8006 | 发放/撤销审计；唯一 `(run_id, drop_uid)` |
| `market_reconciliation` | `id` | `steam_id`、`window_start`、`window_end`、`diff_json`、`resolved_at` | 8006 | 市场/退款对账记录；不记买卖双方 |
| `idempotency_key` | `(scope, key)` | `response_hash`、`created_at`、`expire_at` | 通用 | 幂等 |
| `outbox_event` | `id` | `aggregate_id`、`type`、`payload`、`state`、`retry_count`、`next_retry_at` | 8003/8004/8005/8006 | 异步重试（含 Steam Inventory 发放/撤销） |

**`tower_run` 示例（示意，不落盘）**：

```sql
CREATE TABLE tower_run (
  run_id           BINARY(16)      NOT NULL,
  party_id         BINARY(16)      NOT NULL,
  tower_id         VARCHAR(32)     NOT NULL,
  season_id        INT UNSIGNED    NOT NULL DEFAULT 0,
  mode             TINYINT UNSIGNED NOT NULL,      -- 0 SOLO, 1 COOP, 2 RANKED_WEEKLY
  party_size       TINYINT UNSIGNED NOT NULL,
  difficulty_tier  TINYINT UNSIGNED NOT NULL,      -- 0 N, 1 H, 2 NM
  state            TINYINT UNSIGNED NOT NULL,
  ds_id            VARCHAR(64)     NOT NULL DEFAULT '',
  run_seed         BIGINT UNSIGNED NOT NULL,
  ranked_week      VARCHAR(8)      NOT NULL DEFAULT '',
  ranked_seed      BIGINT UNSIGNED NOT NULL DEFAULT 0,
  layout_difficulty_index DECIMAL(8,4) NOT NULL DEFAULT 1.0000,
  effective_floor  DECIMAL(12,4)   NOT NULL DEFAULT 0.0000,
  normalized_elapsed_ms BIGINT UNSIGNED NOT NULL DEFAULT 0,
  content_version  VARCHAR(32)     NOT NULL,
  mapgen_version   VARCHAR(32)     NOT NULL,
  module_pool_version VARCHAR(32)  NOT NULL,
  difficulty_table_version VARCHAR(32) NOT NULL,
  difficulty_normalization_table_version VARCHAR(32) NOT NULL,
  skill_config_version VARCHAR(32) NOT NULL,       -- 8002 技能配置版本（Run 内冻结）
  resonance_config_version VARCHAR(32) NOT NULL,   -- 8002 共鸣/羁绊配置版本
  combo_config_version VARCHAR(32) NOT NULL,       -- 8002 组合技配置版本
  combat_rules_version VARCHAR(32) NOT NULL,       -- 战斗公式/判定规则版本
  combat_digest    CHAR(64)        NOT NULL DEFAULT '',  -- 战斗回放摘要（结算与抽样校验）
  loot_snapshot_sha CHAR(64)       NOT NULL,
  started_at       BIGINT UNSIGNED NOT NULL DEFAULT 0,
  ended_at         BIGINT UNSIGNED NOT NULL DEFAULT 0,
  result_sig       VARBINARY(128)  NOT NULL DEFAULT '',
  fail_reason      VARCHAR(255)    NOT NULL DEFAULT '',
  PRIMARY KEY (run_id),
  INDEX idx_party (party_id),
  INDEX idx_season_tower (season_id, tower_id),
  INDEX idx_ranked_week (season_id, ranked_week, tower_id),
  INDEX idx_state (state)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

**`item_instance` 绑定与唯一性示例（示意，不落盘）**：

```sql
CREATE TABLE item_instance (
  instance_id     BINARY(16)      NOT NULL,
  steam_id        BIGINT UNSIGNED NOT NULL,
  item_id         VARCHAR(64)     NOT NULL,
  item_type       TINYINT UNSIGNED NOT NULL,   -- 1 塔之石, 2 塔之石碎片, 3 消耗品, 4 塔门碎片
  bound           TINYINT(1)      NOT NULL DEFAULT 1,  -- 一律绑定，无解绑入口
  loot_scope      TINYINT UNSIGNED NOT NULL,   -- 0 PERSONAL, 1 TEAM
  owner_steam_id  BIGINT UNSIGNED NOT NULL,    -- 个人掉落归属
  gate_id         VARCHAR(32)     NOT NULL DEFAULT '', -- 仅塔门碎片
  source          VARCHAR(64)     NOT NULL,
  run_id          BINARY(16)      NULL,
  drop_uid        VARCHAR(64)     NOT NULL DEFAULT '',
  state           TINYINT UNSIGNED NOT NULL,
  created_at      BIGINT UNSIGNED NOT NULL,
  PRIMARY KEY (instance_id),
  UNIQUE KEY uk_run_drop (run_id, drop_uid),
  UNIQUE KEY uk_gate_shard (steam_id, item_id, gate_id),  -- 塔门碎片一人一门唯一
  KEY idx_steam_type (steam_id, item_type)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

> `uk_gate_shard` 仅对 `item_type=4` 生效：MySQL 可用生成列（`gate_key = IF(item_type=4, gate_id, NULL)`）实现条件唯一，避免影响其他类型。

### 6.4 Redis key 设计

| Key | 类型 | 内容 | TTL |
| --- | --- | --- | --- |
| `party:{party_id}` | Hash | 队伍状态、队长、成员槽位、版本 | 24h |
| `player_party:{steam_id}` | String | 当前 `party_id` | 24h |
| `run:{run_id}` | Hash | Run 状态、DS、`run_seed`、`ranked_week`、`ranked_seed`、票据版本、最后心跳 | 7d |
| `run_ticket:{nonce}` | String | 票据单次使用标记 | 5min |
| `ds:{ds_id}` | Hash | 地址、容量、版本、心跳 | 30s |
| `mm:queue:{mode}:{tower_id}:{party_size}:{tier}` | ZSET | 塔前匹配队列，member=`match_ticket_id` | 无（cleaner 摘除） |
| `mm:ticket:{match_ticket_id}` | Hash | 队伍快照、校验结果、`lease_expires_at`、`retry_count` | 10min 续租 |
| `mm:party:{party_id}` | String | 防重复入队 | 与 ticket 一致 |
| `blocklist:{steam_id}` | Set | 拉黑名单镜像（8003 权威在 MySQL） | 24h |
| `mm_restriction:{steam_id}` | String | 匹配冷却截止时间（8008 写、8003 读） | 与处罚一致 |
| `lb:{season}:{tower}:{mode}:{size}:{tier}` | ZSET | 赛季主榜 | 赛季+30d |
| `lb:ranked:{season}:{week}:{tower}:{mode}:{size}:{tier}` | ZSET | 每周巅峰榜 | 周+30d |
| `ranked_seed:{season}:{week}` | String | 本周 `ranked_seed` 与版本，8003/8005 读取 | 周+7d |
| `eligibility:{steam_id}` | String | 8008 资格缓存 | 60s |
| `season:{season_id}` | Hash | 当前赛季状态/塔列表 | 1h |
| `mail_unread:{steam_id}` | Hash | 未读/未领取邮件计数与最近 `expire_at` | 30d |
| `cosmetic_sync:{steam_id}` | String | 8006 上次对账时间与版本（防重复全量拉取） | 24h |
| `idem:{scope}:{key}` | String | 幂等响应 | 24h |

**旧 key**：`leaderboard` 保留只读 30 天，迁移完成后删除；不再写入。

### 6.5 迁移顺序

按“契约 → 数据 → 服务 → 联机 → 排名 → 收尾”推进，每一步都有门禁与回滚：

| 步骤 | 动作 | 前置 | 门禁 | 回滚 |
| --- | --- | --- | --- | --- |
| M0 | 冻结版本：新建 `contract_version=2`、`content_version`、`mapgen_version`、`difficulty_table_version`；加 feature flag | 无 | 文档评审通过 | 无（纯标记） |
| M1 | 新增 `session.proto`、`item.proto`；对 `tower_climb/season/anti_cheat` 做加法扩展；跑 protoc 与兼容性检查 | M0 | 旧客户端可编译、旧字段不破；proto lint 通过 | 删除新文件/字段（未上线） |
| M2 | 新建 §6.3 表（只增不改）；实现双写 `player_tower_progress_v2` + 旧表 | M1 | 双写差异 < 0.1%；回填校验通过 | 关双写，旧表仍可用 |
| M3 | 8004 身份切换（已确认）：共鸣并入 8002；`service_config.json`/`CommonDef.h`/CMake 目标改名 `ItemService`，端口保持 8004；新增 `item.proto` 骨架（涉及配置/常量/CMake、`skill_system.proto`、`item.proto`） | M2；D-V2-8004 | 8004 健康检查为 ItemService；8002 共鸣回归通过；端口未变 | 回切旧配置与 8004=SkillResonance 镜像；道具写入暂停 |
| M4 | 8003 内实现 Party/Session/Run 模块 + `AllocationPort`（开发环境静态 DS 池） | M1 | **单人 DS** 固定塔 1 层跑通；票据校验通过 | 关 feature flag |
| M5 | 4 人联机固定塔：DS 权威布局/战斗/掉落、检查点、断线重连 | M4、地图生成增补 M-13/M-14/M-15 | 4 人同 Run 通关；重连 180s 内恢复；无重复进度；客户端无布局权威 | 关 4 人 flag，回单人 DS |
| M6 | 掉落流水线：快照 + DS roll + 8004 校验；先 shadow（只记日志不入库） | M5 | 校验一致率 100%；重复结算不重复发 | 关 shadow/切回直发 |
| M7 | 赛季有限塔 + 无限塔模块库与 per-run 拼装；单人榜 shadow → live | M6 | MP-08 通过；同 run 重放一致、不同 run 变化；榜单口径正确；隔离规则生效 | 关榜单写入 |
| M8 | 主榜归一化 + 组队榜（2/3/4 人 × 3 档）+ Steam 单人榜同步 | M7 | MP-09 通过；`effective_floor` 排序正确；原始层数/结算不受归一化影响；Steam 同步幂等 | 停同步/回滚榜单版本 |
| M9 | 每周 ranked seed 轮换：种子发布、RunConfig 注入、周榜写入、周一冻结与归档自动化 | M8 | 周内同图；`layout_digest` 匹配 golden；旧周只读；新周空榜 | 停周榜，保留主榜 |
| M10 | 归档与收尾：旧 `leaderboard` key 只读、旧进度表只读、赛季/周榜归档 | M9 | 归档完整；旧接口仍可读；监控无异常 | 保留双写一赛季 |
| M11 | 8004 道具域扩展：塔之石/碎片/消耗品/塔门碎片/邮件/流水 + 个人掉落快照；新增 `item_mail`/`mail_attachment`/`tower_gate_unlock`；绑定与唯一约束上线；先 shadow 校验个人掉落 | M6；8004 契约冻结 | 个人掉落每人独立、互不可见；塔门碎片唯一约束生效；邮件 30 天过期与领取幂等；绑定不可被客户端改写；**P-14 档位规则校验通过（金红无整石、两池保底隔离）** | 关邮件/塔门碎片入口，回全队掉落口径 |
| M12 | 8006 改为 CosmeticService：新增 `cosmetic.proto` + Steam Inventory 沙箱联调；`trading.proto` 冻结；外观掉落走 DS→8003→8006；市场/退款对账上线 | M11；D-V2-8006 | 外观发放幂等；Steam Inventory 与本地镜像一致率 100%；退款撤销可追溯；无玩家交易入口 | 停外观掉落与对账，回滚 8006 旧镜像；已发放外观保留 |
| M13 | 三类材料：`item_type` 加 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL`；`item_instance` 加 `container`/`season_id`/`expires_at`；`ConsumeItems` 批量扣减；8001 突破、8002 变体、8005 赛季材料对账 | M11 | 材料页不占消耗品/仓库格；堆叠 999；必成突破、秘典每层 ≤1、赛季材料 20/5 且到期作废；过期前 7 天邮件 | 停材料发放入口；已发放材料保留，不回滚 |
| M14 | 塔前匹配池：8003 `MatchmakingModule` + `MatchmakingService`；Redis 权威队列；拉黑表 `player_blocklist` 与 `BlockPlayer` 上线 | M2/M3、M13 | 满员才开；DLC/无限塔不入队；重启不丢队列；不自动降人数；拉黑双方不同队 | 关闭匹配入口，回邀请制；队列与 ticket 保留只读 |
| M15 | 举报与冷却：8008 `SubmitReport`/`GetReportStatus`/`SubmitAppeal` + `report_ticket`/`report_evidence`/`matchmaking_restriction`；8003 只读冷却 | M14 | 三入口统一受理；证据取 DS 事件流；仅挂机/掉线滥用自动冷却；申诉 7 天；不改 Steam 好友 | 停自动冷却，只保留人工受理；已生效冷却不延长 |

**顺序理由**：

- 先契约后代码：避免“先写实现再改 proto”造成返工；
- 先数据后服务：v2 表与双写先就位，8003 才能安全切换；
- 先单人后多人：4 人问题最多，先用单人验证 DS 控制面；
- 先影子后生效：掉落与榜单是资损/公信力高风险，必须 shadow；
- 先主榜后周榜：主榜验证归一化与排序，再引入周种子轮换，避免两套口径同时上线；
- **先道具后外观**：8004 的个人掉落、绑定与邮件先稳定，8006 才接入 Steam Inventory；外观无数值，放在最后可避免经济系统同时变更；
- **先材料后匹配**：材料只动 8004 与角色/技能/赛季三处表，匹配池依赖拉黑表；先材料可避免匹配联调时被道具问题干扰；
- **先匹配后举报**：匹配只需要拉黑，冷却可以在举报上线前为空；举报证据依赖已有 DS 遥测，放在最后不影响核心玩法；
- 最后才停旧口径：旧客户端/旧赛季数据需要一个赛季的兼容窗口。

### 6.6 回滚与兼容

| 场景 | 回滚动作 |
| --- | --- |
| 新 proto 导致旧客户端异常 | 新 RPC 走独立 service/字段；旧客户端不调用即不受影响 |
| 双写差异 | 关双写，以旧表为准；v2 表保留待修 |
| 8004 切换失败 | 回切 Deployment/Config 到 `SkillResonanceService` 镜像；道具写入暂停，结算进 outbox；不删除已写 item 数据 |
| DS 分配不稳定 | 降级为单人本地（仅非排名）；排名模式暂停开局 |
| 掉落校验不一致 | 停 Commit，保留事件；人工核对后补发 |
| 榜单异常 | 冻结主榜，按 `season_floor_record` 重算；Redis 可重建 |
| 周榜异常 | 冻结当周周榜，按 `season_ranked_weekly_record` 重算；不跨周补写 |
| 邮件异常 | 暂停 `GrantByMail`/`ClaimMail` 写入口；已生成邮件保留，过期时间不改；核对 `mail_attachment` 与 `item_ledger` |
| 塔门碎片重复发放 | 保留首个实例，其余按配置折算为塔之石碎片并写 `GATE_SHARD_CONVERTED`；不静默删除 |
| 8006 切换失败 | 回切旧镜像与配置；外观掉落暂停进 outbox，不丢失；Steam Inventory 已发放的外观不回滚 |
| 退款/对账差异 | 以 Steam 为准更新镜像，写 `market_reconciliation`；不批量回收已装备外观；差异单人工复核 |

---

## 7. 部署与平台

### 7.1 进程与端口

| 组件 | 端口/协议 | 扩容方式 | 备注 |
| --- | --- | --- | --- |
| 8001–8008 | gRPC + mTLS | 无状态水平扩容；8003 的 Party/Run/DS 状态必须落共享 Redis + MySQL，不依赖粘性会话 | 端口不变 |
| 8003 RunControl | gRPC + mTLS，独立监听 | 与 8003 同进程，可独立限流；DS 心跳可落任意实例 | 仅 DS 可达 |
| DS | UDP 游戏端口 + 查询端口 | Agones/云游戏服务器池 | 不在 8001–8008 内 |
| Allocator | Agones CRD/云 API | 基础设施 | 8003 通过 `AllocationPort` 调用 |
| MySQL/Redis | 内网 | 主从/集群 | 8003 的 Run 状态需 Redis 持久化 + MySQL 落库 |

### 7.2 平台结论

- **客户端**：Win64，单平台交付。`TargetPlatforms: Windows` 与 Build.cs 的 Win64 Steam SDK 路径保持不变。Steam Deck（Linux）客户端不在本里程碑承诺。
- **DS**：首期 Win64，复用 MSVC 2022 工具链，降低打包风险；**D-09 已确认（2026-12-23）：首发只承诺 Win64 DS**，Linux DS 作为第二阶段专项、不进入首发验收与排期，前置条件：
  - 运行时不含 Python/扩散依赖（本文已满足）；
  - FMOD/Steamworks 的 Linux 原生库可用；
  - 拼装器使用定点/整数，跨平台逐位一致；
  - Agones/Linux 镜像与日志链路验证通过。
- **为什么 DS 首期不用 Linux**：当前仓库服务端按 Windows/MSVC 编写，Linux 未验证；在“8 进程尚不可构建”的阶段同时引入 Linux DS 会把构建问题叠加。先 Win64 打通端到端，再评估 Linux 成本。

> **平台承诺（D-09 已确认）**：首发验收范围 = Win64 客户端 + Win64 DS（Agones/静态池均为 Windows 镜像）；Linux DS、SteamOS/Deck 客户端均属第二阶段，不作为首发门禁项，也不写入对外宣传节奏。

### 7.3 容量与性能预算

| 项 | 目标 |
| --- | --- |
| DS tick | 30Hz |
| 单 DS 承载 | 首期 1 个 Run（1–4 人）；稳定后评估多 Run |
| 单客户端下行 | ≤ 64 KB/s（相关性裁剪后） |
| 单客户端上行 | ≤ 8 KB/s |
| StartRun → 可操作 | ≤ 10s（不含内容下载） |
| 分配 DS | P99 ≤ 3s |
| 层切换 | ≤ 2s（固定塔预烘焙）/ ≤ 3s（无限塔拼装） |
| 心跳 | 5s/次；15s 丢失判 unhealthy |
| 结算 | P99 ≤ 2s（不含异步重试） |
| 榜单读 | P99 ≤ 50ms |
| 8003 会话 RPC | P99 ≤ 100ms |

### 7.4 可观测性

- 全链路带 `run_id`、`party_id`、`steam_id`、`season_id`、`tower_id`、`floor_index`、`ranked_week`；
- 指标：开局成功率、分配耗时、DS 心跳丢失率、重连率、结算成功率、掉落校验拒绝率、榜单写入延迟、隔离率；
- 日志：结构化 JSON，敏感字段脱敏；保存 30 天；
- 告警：DS 无容量、结算积压、校验拒绝率突增、榜单写入失败、赛季切换失败。

---

## 8. 风险与待拍板

### 8.1 风险

| ID | 风险 | 概率 | 影响 | 响应 |
| --- | --- | --- | --- | --- |
| R-01 | 8004 身份冲突未拍板，导致接口返工 | 高 | 高 | **已关闭（D-V2-8004）**：8004=ItemService、共鸣并入 8002、端口不变；按 M-V2-01–05 迁移 |
| R-02 | 地图生成增补 v1.0 的客户端布局权威假设与 4 人权威冲突 | 高 | 高 | **已处理**：地图生成增补已升 v1.3，DS 唯一权威；见 §4.3 |
| R-03 | 拼装器模块库多样性不足，无限塔观感重复 | 中 | 中 | 扩充模块数量/旋转/装饰变体；多 `run_seed` 抽样盲评；周榜固定种子用于横向比较 |
| R-04 | 所有模式都走 DS，服务器成本高 | 高 | 中 | 评估排队/合服/按赛季限时；优化 DS 密度；不做本地权威降级 |
| R-05 | UE5.3 4 人同步与技能 GAS 预测复杂度 | 中 | 高 | 先做 4 人垂直切片；限制同屏怪物/特效；性能门禁 |
| R-06 | proto 加法扩展仍可能破坏旧客户端序列化 | 低 | 中 | 独立 service/字段；兼容性测试；灰度 |
| R-07 | 双写漂移导致进度不一致 | 中 | 中 | 差异监控、回填脚本、以 v2 为准的切换门禁 |
| R-08 | 断线重连被用于规避死亡 | 中 | 中 | 驻留状态、战斗计时不重置、频繁重连进观察名单 |
| R-09 | 掉落校验与 DS 版本不一致 | 中 | 高 | 快照哈希随 Run 冻结；版本不匹配拒绝结算并告警 |
| R-10 | TcaplusDB 客户端缺失 | 高 | 低 | V2.1 用 MySQL/Redis，接口留扩展点 |
| R-11 | 内容热修破坏榜单可比性 | 中 | 中 | 版本随 Run 冻结；主榜按归一化排序并标注版本；周内禁止热修，紧急情况作废本周 |
| R-12 | 8003 同时承担会话与内容，故障域过大 | 中 | 中 | 模块隔离、独立限流、拆分触发条件（§2.2） |
| R-13 | 每 Run 布局不同导致主榜方差大 | 高 | 中 | D 方案归一化（钳制 ±10%）+ 周榜固定种子；极端布局由 8008 标记复核；不拆种子组 |
| R-14 | `run_seed`/`ranked_seed` 泄露导致挑图 | 中 | 高 | 种子只下发 DS；客户端不可见；`run_id` 服务端生成；周榜种子按周发布；开局频率限制 |
| R-15 | 重连/重放重新拼装导致布局变化 | 中 | 高 | 种子随 Run 冻结；DS 保留楼层实例/快照；同 run 重放逐位一致 |
| R-16 | 归一化权重（D 方案）引发公平性争议 | 中 | 中 | 权重与钳制写进 `difficulty_normalization_table_version`；展示原始层数与有效层数；赛季前公示 |
| R-17 | 周榜种子被提前泄露/针对性练习 | 中 | 中 | 周一统一发布；只下发 DS；周内同图允许练习但取最好成绩；异常开局审计 |
| R-18 | 周切换边界写入旧榜/双写 | 中 | 高 | 周一 00:00 UTC 停写；30 分钟宽限；Redis 旧键只读；归档幂等；监控迟到写入 |
| R-19 | 近战延迟补偿被滥用（伪造高延迟/位置回退）获取不公正命中或规避伤害 | 中 | 高 | 回退窗口硬上限 200ms；位置历史只由 DS 采样；服务端按 RTT 分档下限校验；异常延迟分布进 8008 观察名单；见 §3.7.4 |
| R-20 | 组合技 2s 确认窗口内掉线/恶意取消导致确认人数反复重算、全队 CD 被空转 | 中 | 中 | 确认人数只减不增；发起者掉线立即取消且不进入结算；窗口超时按已确认人数降级或取消；全队 CD 仅在成功释放时进入；见 §3.7.3 |
| R-21 | 确定性 RNG 或战斗规则版本不一致导致回放校验漂移、误判作弊 | 中 | 高 | `combat_rules_version` + 4 个配置版本随 Run 冻结；`combat_digest` 重放逐位比对；版本不匹配只告警不处罚；见 §3.7.4/§3.7.5 |
| R-22 | 客户端预测与 DS 结果偏差过大（命中/闪避/扣费）造成体感回滚与投诉 | 中 | 中 | 客户端只预测表现不预测结果；偏差超阈值打点；关键资源（体力/法力/共鸣/羁绊）不做乐观扣除；见 §3.3/§3.7.4 |
| R-23 | 8002 配置热更破坏进行中 Run 的技能结算或回放复算 | 中 | 高 | Run 内冻结 `skill/resonance/combo_config_version`；热更只对新 Run 生效；旧版本配置保留只读至赛季结束；见 §3.7.5 |
| R-24 | 塔门碎片重复发放/跨塔复用导致塔门被绕过或进度串档 | 中 | 高 | `(steam_id, tower_id, gate_id)` 条件唯一；重复获得折算为塔之石碎片并写流水；跨塔校验 `GATE_SHARD_MISMATCH`；见 §3.8.2 |
| R-25 | 个人掉落快照与共享奖励口径混淆，导致同队重复发或互相抢掉落 | 中 | 高 | `loot_scope` 显式区分 `PERSONAL`/`TEAM`；`drop_uid` 并入 `steam_id`；`owner_steam_id` 强制校验；先 shadow 对比；见 §3.8.3 |
| R-26 | 邮件 30 天过期引发玩家争议，或背包满导致领取部分成功 | 中 | 中 | 过期前 3 天提醒；过期写 `MAIL_EXPIRED` 审计；领取全有或全无；正文保留 7 天只读；见 §3.8.4 |
| R-27 | Steam Inventory 回调丢失/重复，本地镜像与 Steam 不一致，或 itemdef 可交易配置误配 | 中 | 高 | 发放/撤销幂等键 + outbox；定时对账并告警；以 Steam 为准；itemdef 配置走发布评审，禁止运行期修改可交易性；见 §3.8.5 |
| R-28 | 退款撤销与市场成交无逐笔事件，导致客服无法解释外观归属 | 中 | 中 | `ApplyRefund` 幂等置 `REVOKED`；`market_reconciliation` 记录窗口差异；对外口径以 Steam 记录为准；不对已装备外观做游戏内回收；见 §3.8.5 |
| R-29 | 掉落表配置错误或热更导致金/红出现整石，或整石保底与碎片保底串池，破坏 P-14 经济口径 | 中 | 高 | 快照发布期静态校验（金红 `whole_stone_allowed=0`、无 `TOWER_STONE` entry）+ 8004 结算期拒绝；两池独立计数；`tier_rule_version` 随快照冻结；MP-12 阻断；见 §3.8.3 |
| R-30 | 匹配队列丢单、重复出队或进程重启后卡死，导致玩家无限等待 | 中 | 高 | Redis 权威 + Lua 原子摘取 + ticket 幂等 + `lease` 续租 + cleaner 5s 扫描；重启 rehydrate；见 §2.3.1 |
| R-31 | 少人开高人数局、自动降人数或 BOT 补位，破坏组队榜口径 | 中 | 高 | 满员校验 M-7；`party_size` 以服务端快照为准；不自动降人数/BOT；见 §2.3.1 |
| R-32 | 举报被刷或误判导致误冷却，或拉黑被用来规避正常匹配 | 中 | 中 | 每目标每日限 3 次；证据只取 DS 事件流；自动处罚仅挂机/掉线滥用；7 天申诉；拉黑上限 200 且双向校验；见 §5.8 |
| R-33 | 赛季材料过期争议、材料页容量错算，或突破跨服务扣减不一致 | 中 | 高 | 提前 7 天邮件 + 过期审计；`container=MATERIAL` 独立容量；`ConsumeItems` 原子批量 + 幂等键 + 8001 失败回滚；见 §3.8.7 |

### 8.2 待拍板

| # | 事项 | 建议 | 影响 |
| --- | --- | --- | --- |
| Q-1 | 8004 改为 ItemService，共鸣并入 8002 | **已确认（D-V2-8004）**；端口不变，迁移见 V2 服务边界文档 | 本文全部 8004 接口 |
| Q-2 | 无限塔模块库规模/变体数量 | **已确认（2026-12-23）**：每主题 **60** 个模块（固定塔共用 24 + 无限塔扩展 36），8 主题共 **480**；按 1.0 人日/模块计 B 包 192→480 人日（+288），采购清单 v1.4 已回填 | 观感、包体、拼装质量；B 包工作量与预算（+288 人日 / ¥25.9–43.2 万） |
| Q-3 | 单人是否也强制 DS | **已定：是**；所有模式统一 DS，不保留本地权威分支 | 成本；见 R-04 |
| Q-4 | 组队榜是否允许随机匹配补位 | **已确认（D-02，2026-12-23）：不允许**，只收预组队（`party_origin=PRE_MADE`）；匹配队伍不进榜 | 公平性、匹配时长；分榜数固定 12 主榜 + 12 周榜 |
| Q-5 | 主线塔是否加速通榜 | **已确认（D-03，2026-12-23）：首期不做**，只保留无限塔榜；未来要做则主线也走 DS | 成本、范围；反作弊面收敛到无限塔榜 |
| Q-6 | Linux DS 时间点 | **已确认（D-09，2026-12-23）：首发只承诺 Win64 DS**，Linux DS 放第二阶段专项（前置四条见 §7.2），不写入首发验收 | 部署成本、SteamOS 支持；首发镜像体系只做 Windows |
| Q-7 | 掉落未拾取是否补发 | **已确认（D-04，2026-12-23）：不补发**，只结算已拾取部分；不转邮件、不折算 | 玩家体验 vs 经济控制；邮件量与掉落解耦 |
| Q-8 | 赛季热修是否重置主榜 | **已确认（D-07，2026-12-23）：不重置**；主榜按 Run 冻结的 `content_version` 标注，旧 Run 不被新版本重算；周榜按周自然冻结 | 公平性、运营沟通；运营日历 §2.3 |
| Q-9 | 周榜切换时点 | **已确认（D-10，2026-12-23）：周一 00:00 UTC** 全球同刻换图；界面只做本地时区**展示换算**，**不按各时区本地零点分别切换** | 全球公平性、运营排班；与运营日历的周常重置时钟分开标注 |
| Q-10 | 周内紧急热修 | **已确认（D-08，2026-12-23）：当周作废**并标记“无奖励”，不补发、不换 `ranked_seed`、不顺延 | 公平性 vs 可用性；运营日历 §2.3 与公告 24 h 时限 |
| Q-11 | 周榜种子数量与公示 | **已确认（D-15）**：每塔每周 1 个 `ranked_seed`；公示公式与周标识，不公示布局惩罚权重 | 周榜轮换、运营公告 |
| Q-12 | 归一化的影响范围 | **已确认（D-16）**：只影响排序与展示；结算档位按原始层数 | 榜单、奖励、审计 |
| Q-13 | 8006 是否保留玩家交易 | **已确认（D-V2-8006）**：改为 `CosmeticService`（Steam 外观库存与市场），不做玩家间交易；端口 8006 不变 | 8006 契约、外观掉落、退款对账 |
| Q-14 | 塔之石/碎片/消耗品是否可交易 | **已定：全部绑定**；塔之石消耗规则与合成比例由 8003 内容配置，不在本文定数值 | 经济模型、掉落权重 |
| Q-15 | 邮件附件过期时长 | **已定：30 天**；过期作废并审计，不补发 | 客服口径、补偿流程 |

---

## 9. 验收要点

| # | 验收项 | 通过标准 |
| --- | --- | --- |
| V-01 | 8 进程启动 | 8001–8008 全部可启动、健康检查通过、配置读取一致 |
| V-02 | 单人固定塔 | 单人经 DS 进入 32 座塔中任意一座，通关后进度写 `(steam_id, tower_id)`；客户端无布局/战斗权威 |
| V-03 | 4 人联机 | 4 人同 Run、同层、同几何；队伍准备/开局/结算完整 |
| V-04 | 断线重连 | 180s 内重连恢复角色/层/怪物血量/掉落归属；超时 ABORTED |
| V-05 | DS 权威 | 客户端改伤害/冷却/掉落无效；DS 校验拒绝异常 |
| V-06 | 掉落幂等 | 同一 `run_id` 重复结算 10 次，道具数量不变 |
| V-07 | 赛季无限塔 | 生成层、难度档、人数缩放正确；同 run 重放逐位一致；不同 run 布局变化；周榜同周同图；固定塔预烘焙加载成功 |
| V-08 | 主榜口径 | 每座塔 12 个主榜（单人/2/3/4 人 × 3 档）互不污染；不按种子分组；`effective_floor` 排序正确；**结算档位按原始层数**，不受归一化影响 |
| V-09 | 反作弊 | 低于最短时间/异常 DPS 的结果被隔离，不上公共榜；封禁账号不能开局 |
| V-10 | 赛季切换 | 冻结后新 Run 被拒；旧 Run 结果归旧赛季；归档完整 |
| V-11 | 兼容性 | 旧客户端（旧 proto）可继续使用旧接口；新客户端向后兼容 |
| V-12 | 故障演练 | DS 杀死、全员掉线、8004/8005 宕机、重复提交，均有确定结果且不资损 |
| V-13 | per-run 可复现 | 同 `run_id + run_seed` 重连/重放逐位一致；换 `run_id` 布局变化；客户端无法获取种子或本地重生成 |
| V-14 | 周榜 | 周一 00:00 UTC 切换；**每塔每周仅 1 个 `ranked_seed`**，同周 `layout_digest` 匹配 golden；旧周只读归档；**奖励档位按原始层数**；跨周成绩不混榜 |
| V-15 | 近战判定 | 近战命中/格挡/无敌帧只由 DS 碰撞判定；客户端伪造命中或 i-frame 不生效；回退窗口 ≤ 200ms 且位置历史只来自 DS 采样 |
| V-16 | 远程/技能数值判定 | 命中/闪避/暴击按 DS 持有的种子与公式结算；同 `run_id + floor_index + encounter_id` 重放结果逐位一致；客户端不持有 `combat_seed`/`cast_seed` |
| V-17 | 组合技 | 2s 确认窗口按时序推进；确认人数 2/3/4 对应降级档位正确；确认者掉线重算、发起者掉线取消、窗口超时按规则处理；全队 CD 只在成功释放时进入且不因重试重置 |
| V-18 | 战斗资源权威 | 体力/法力/技能 CD/个人共鸣/全队羁绊只由 DS 变更；客户端扣减/回复/重置请求全部被拒或忽略；重连后资源与 CD 由 DS 快照恢复 |
| V-19 | 8002 配置冻结与复算 | Run 创建时冻结 `skill/resonance/combo_config_version` 与 `combat_rules_version`；热更不影响进行中 Run；用 `CombatReplay` 可复算出相同 `combat_digest` |
| V-20 | 个人掉落 | 4 人同 Run 每人的 `GetLootSnapshot(run_id, steam_id)` 只含自己的掉落；`drop_uid` 含 `steam_id`；拾取他人掉落返回 `DROP_NOT_ELIGIBLE`；共享奖励仍为全队一份 |
| V-21 | 绑定与塔门碎片 | 塔之石/碎片/消耗品/塔门碎片入库即 `bound=true`，无解绑与交易入口；同一玩家同一塔门重复获得按配置折算并写流水；跨塔使用返回 `GATE_SHARD_MISMATCH` |
| V-22 | 邮件 | 附件 `expire_at` 为创建后 30 天；过期未领取返回/记录 `MAIL_EXPIRED` 且不入库；`ClaimMail` 重复 10 次不重复发放；背包满返回 `INVENTORY_FULL` 且邮件保持未领取 |
| V-23 | 8006 外观与市场 | 8004 与 8006 不互写物品；外观发放/撤销幂等且与 Steam Inventory 对账一致率 100%；市场只对账不撮合；退款后状态置 `REVOKED` 且不影响战力/榜单；无玩家交易入口 |
| V-24 | P-14 掉落与保底 | 蓝整石掉率 300bp、紫 120bp；金/红快照中不存在 `TOWER_STONE` entry，伪造金红整石结算被拒并记录 `WHOLE_STONE_FORBIDDEN`；整石保底只在蓝/紫池触发，金/红只出碎片；两池计数互不影响且 Run 结束清零 |
| V-25 | 塔前匹配 | 目标 1 人直接单人进；2–4 人满员才开；DLC 塔与无限塔不入队；只校验发起者上界；超时三选一且不自动降人数；进程重启后队列可恢复 |
| V-26 | 举报与拉黑 | 三个入口统一 `SubmitReport`；证据取 DS 事件流且不要求录像；仅挂机/掉线滥用自动冷却；7 天申诉；拉黑后不同队/不可邀请/表情屏蔽且不改 Steam 好友 |
| V-27 | 三类材料 | 材料页独立且不占 20/100 格、堆叠 999；**基础上限 60，突破点 60–110 共 6 次、每次 +10 至 120**，消耗 2/3 交替且必成；秘典首领层 4% 且每层 ≤1；赛季材料 20/5、到期作废、提前 7 天邮件 |
| V-28 | 契约增量分级 | 新增 RPC 不新增进程/端口；8004 P0 由 16 增至 17（仅 `ConsumeItems`）；8008/8003 新增 RPC 不计入 8004 P0；材料只加枚举/字段与表，不改既有字段语义 |

---

## 附录 A：状态与字段速查

### A.1 Run 状态

| 状态 | 含义 | 允许的下一步 |
| --- | --- | --- |
| CREATED | 已创建，未分配 | ALLOCATING / FAILED |
| ALLOCATING | 正在分配 DS | ALLOCATED / FAILED |
| ALLOCATED | 已分配，DS 未就绪 | LOADING / FAILED |
| LOADING | DS 拉配置、加载层 | ACTIVE / FAILED |
| ACTIVE | 战斗进行中 | SETTLING / ABORTED |
| SETTLING | 结算中 | SETTLED / FAILED |
| SETTLED | 完成 | 终态 |
| ABORTED | 中止（掉线/心跳丢失） | 终态，可保留进度 |
| FAILED | 失败（分配/加载/结算） | 终态 |

### A.2 榜单 Key 速查

```
lb:{season_id}:{tower_id}:solo:1:{N|H|NM}
lb:{season_id}:{tower_id}:coop:2:{N|H|NM}
lb:{season_id}:{tower_id}:coop:3:{N|H|NM}
lb:{season_id}:{tower_id}:coop:4:{N|H|NM}

lb:ranked:{season_id}:{YYYY-Www}:{tower_id}:solo:1:{N|H|NM}
lb:ranked:{season_id}:{YYYY-Www}:{tower_id}:coop:2:{N|H|NM}
lb:ranked:{season_id}:{YYYY-Www}:{tower_id}:coop:3:{N|H|NM}
lb:ranked:{season_id}:{YYYY-Www}:{tower_id}:coop:4:{N|H|NM}
```

### A.3 关键字段来源

| 字段 | 来源 | 是否可信 |
| --- | --- | --- |
| `run_id` | 8003 CSPRNG | 是 |
| `run_seed` | 8003 派生，随 Run 冻结 | 是（客户端不可见） |
| `ranked_week` / `ranked_seed` | 8003/8005 按周发布并冻结 | 是（客户端不可见） |
| `layout_difficulty_index` | DS 计算并签名上报；8005 按 `difficulty_normalization_table_version` 复算 | 是（仅归一化/审计） |
| `effective_floor` | 8005 计算 | 是（排序/展示，不改原始层数） |
| `floor_reached` | DS 检查点/结果 | 是（签名） |
| `elapsed_ms` | DS 单调时钟 | 是（签名） |
| `pickup_events` | DS | 是（签名 + 8004 校验） |
| `result_sig` | DS | 是（8003 校验） |
| `eligibility` | 8008 | 是（服务端规则） |
| `content_version` | 8003/内容包 | 是 |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：4 人联机会话/队伍/匹配/进场/重连归属；DS 战斗与掉落权威；赛季无限塔生成/难度/种子/记录/榜单；proto/schema 变更清单与迁移顺序；8003/8004 接口关系 | 架构 |
| v1.1 | 2026-12-21 | 权威模型收敛：所有模式（含单人）统一 DS；DS 为布局/战斗/掉落唯一权威；客户端仅输入与表现；Python core 仅离线生产/校验。更新 §3.1 权威矩阵、§4.1 生成落点、§4.3 golden 对齐、§8 风险/待拍板；不改 proto/schema | 架构 |
| v1.2 | 2026-12-21 | 无限塔改为 per-run 种子链（含 `run_id`），同队一致、重复挑战有变化；取消前 K 层预烘焙，固定塔仍全量预烘焙；DS 从模块库拼装；排名模型加入 `run_seed`/`seed_group`/`layout_difficulty_index`，明确 8005 分组与归一；更新 MP-08、迁移项、风险与验收。不改 proto/schema | 架构 |
| v1.3 | 2026-12-21 | 排名口径改为“归一化主榜 + 每周 ranked 巅峰榜”，取消 `seed_group` 分榜；主榜按赛季/塔/难度档/人数分榜，用 D 方案 `effective_floor` 排序（钳制 ±10%，不改实际层数/结算）；`run_seed`/`ranked_seed` 只用于复现/审计/周榜校验；更新数据模型、迁移 M8–M10、MP-09、R-16–R-18、V-14。不改 proto/schema | 架构 |
| v1.4 | 2026-12-21 | **已确认 D-V2-8004**：8004 改名 ItemService、端口不变；技能共鸣并入 8002；关闭 A-02/A-03/C-16/R-01/Q-1；同步 `item.proto`、`skill_system.proto`、M3/M-V2 迁移与回滚。不改 proto/schema | 架构 |
| v1.5 | 2026-12-21 | **已确认 D-15/D-16**：每塔每周 1 个 `ranked_seed`，公示种子公式但不公示布局惩罚权重；归一化只影响排序/展示，结算档位按原始层数；确认 8005 周榜轮换、排名、结算与归档口径。不改 proto/schema | 架构 |
| v1.6 | 2026-12-21 | 补战斗权威与联机同步：混合判定（近战实时碰撞 + i-frame、远程/技能命中闪避数值）、DS 战斗状态与组合技 2s 窗口/降级/掉线/全队 CD、近战 200ms 延迟补偿与确定性 RNG/回放校验、8002 职责扩展与 proto 方案（只提方案）。新增 §3.7、MP-10/MP-11、R-19–R-23、V-15–V-19，同步 §6.2/§6.3。不改 proto/schema | 架构 |
| v1.7 | 2026-12-21 | **已确认 D-V2-8006**：8006 改为 CosmeticService（Steam 外观库存与市场），不做玩家交易；新增 §3.8 道具与经济结构（六类物品归属、全绑定、塔门碎片唯一、联机个人掉落快照、邮件 30 天、Steam Inventory/Market/退款边界）、§5.7；更新 §3.4/§5.2/§5.3/§5.6/§6.2/§6.3/§6.4/§6.5/§6.6、MP-12、R-24–R-28、V-20–V-23。只提方案，不改 proto/schema | 架构 |
| v1.8 | 2026-12-21 | 对齐 **P-14**（道具与经济 14 项定稿）：蓝整石 300bp、紫 120bp，金/红整石=0 且无整石掉落路径；个人保底改为**分池**（整石保底仅蓝/紫，金/红只走碎片保底）；更新 §3.4 L-4/L-7/L-9、§3.8.3、MP-12、§6.2/§6.3（`loot_tier_rule`）、M11、R-29、V-24、A-11。只提方案，不改 proto/schema | 架构 |
| v1.9 | 2026-12-21 | 三处边界裁定：**①塔前匹配**归 8003 内 `MatchmakingModule`、Redis 权威、满员才开、DLC/无限塔不入队（§2.3.1、M14）；**②举报**归 8008 受理/证据/自动冷却，8003 执行拉黑与冷却（§5.8、M15）；**③三类材料** `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL` 独立材料页、突破扣减在 8004（§3.8.7、M13）。同步 §6.2/§6.3/§6.4、R-30–R-33、V-25–V-28、A-12–A-14。只提方案，不改 proto/schema | 架构 |
| v1.10 | 2026-12-21 | 新增 **D-COMM-01 沟通口径**（§2.3.2、A-15）：不做世界频道、不做公会、语音不内置、私聊交给 Steam、沟通只到队伍通道 + 快捷标记与表情；据此改写《概要设计（完整版）》§3.8.1、§3.9.5 与《技能体系模块（优化）详细设计文档》§290/§295 的残留口径，并标注“已作废口径”。不改 proto/schema | 架构 |
| v1.11 | 2026-12-22 | 三类材料正式编号定稿并回填 §3.8.7：**2001 技能秘典、2002 赛季材料、3001 突破材料（塔之心核）**；补 `item_id` 列，标明编号唯一出处与三者不互通。全 Doc 检索确认无其它“待定/占位编号”表述，故无第二处需改。不改 proto/schema | 架构 |
| v1.12 | 2026-12-22 | §5.8 新增 RPC 方案表补一行 **8008 管理面 `AntiCheatAdminService`**（`UpdateReportTicketStatus`/`ApplyPunishment`，运营后台专用、token + IP 白名单、幂等必填），指向 V2 §2.5 与 8008 契约核对清单；不改其余口径、不改 proto/schema | 架构 |
| v1.13 | 2026-12-22 | 契约份数对齐（fix/contract-inventory）：§0 基线“8 份契约”改为**9 份**（`cosmetic.proto` 已补、`skill_resonance.proto` 已删除，8002 只注册 `SkillSystemService`）。§5.7 的 8006 RPC 组不变，按 `cosmetic.proto` 落地 | 架构 |
| v1.14 | 2026-12-23 | **Q-2 已确认**：无限塔模块库每主题 60（共用 24 + 扩展 36）、8 主题 480；B 包 192→480 人日，采购清单 v1.4 同步（首发 1,744 人日 / ¥168.5–285.3 万，20.1 / 13.4 个月） | 架构 |
| v1.15 | 2026-12-23 | **D-02/D-03/D-04 已确认**：①组队榜只收预组队（`party_origin=PRE_MADE`），匹配队伍不进榜，分榜数固定 12 主榜 + 12 周榜；②首期只对赛季无限塔开榜，主线/DLC/有限塔不做速通榜，反作弊面收敛到无限塔榜；③未拾取掉落不补发、不转邮件，P-14 掉率按 roll 概率表述并记录拾取放弃率。同步 §1.3、§2.2、§2.3.1、§3.1、§3.x 资格表、§3.8.3、§3.8.4 与 Q-4/Q-5/Q-7 | 架构 |
| v1.16 | 2026-12-23 | **D-07/D-08 已确认**：赛季热修不重置主榜、成绩按 Run 冻结版本标注（旧 Run 不重算）；周内紧急热修当周周榜作废、不补发、不换 `ranked_seed`、不顺延。§4.7 三条口径加确认标记，Q-8/Q-10 标已确认；运营日历 v1.1 新增 §2.3 与公告 24 h 时限 | 架构 |
| v1.17 | 2026-12-23 | **D-09/D-10 已确认**：首发只承诺 Win64 DS（Linux DS 第二阶段、不入首发验收，§7.2 补平台承诺汇总）；周榜周一 00:00 UTC 全球同刻换图、界面只做本地时区展示换算、不做分时区切换。A-04、Q-6、Q-9 与 §4.7 生效行同步 | 架构 |
| v1.18 | 2026-12-24 | **契约份数回调为 8**：§0 基线由 9 份改为 8 份（`trading.proto` 已随交易能力下线删除）；§5.7、§6.2 的 “`trading.proto` 退役” 表述保持，V2 不做玩家交易，不写成待实现 | 架构 |
