# 《无尽之塔》Steam发布版 - 概要设计增补：地图生成模块与工程质量体系接入

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.10 |
| 日期 | 2026-12-22 |
| 状态 | 待评审 |
| 文档类型 | 概要设计增补（架构接线 + 契约对齐 + 工程规范落地） |
| 基线 | V2 服务边界：`Server/Common/proto` 8 份契约（`trading.proto` 已下线）、`Server/Config/service_config.json` 8 进程（8001–8008）、`DataLayer/MySQL/schema.sql`、UE5.3 客户端（`Client/`） |
| 关联基线 | 《V2 服务边界文档》v1.1：**D-V2-8004 已确认**（8004 = ItemService，共鸣并入 8002，端口不变） |
| 权威模型 | **DS 是运行时布局、战斗、掉落的唯一权威；客户端只做输入与表现；Python core 只做离线生产与校验**（v1.1 决策，见 §0.4） |
| 无限塔生成 | **普通模式 per-run 种子链（含 `run_id`），同队一致；每周 ranked 模式全服同周同图（`ranked_seed`）；DS 从预烘焙模块库拼装；无限塔不按层预烘焙；固定塔仍全量预烘焙**（v1.3 决策，见 §2.5/§3.5） |
| 排名口径 | **归一化主榜（`effective_floor`，±10%）+ 每周 `ranked_seed` 巅峰榜；`run_seed`/`ranked_seed` 不进入分榜键**（见联机增补 §4.6） |
| 上游文档 | 《地图生成 01-设计方案》v1.3、《02-接口文档》v1.0、《03-实现文档》v1.2、《04-数据格式样例集》v1.0（均在 `Doc/地图生成/`）；《CI 流水线设计》v1.1、《自动校验门禁清单》v1.2、《测试规范与用例规格》v1.2、《验收标准与评审流程》v1.0、《环境搭建指南》v1.0、《运行时与打包指南》v1.1、《性能基线》v1.1、《风险登记册与版本管理规范》v1.0、《文档体系总览》v1.8、《需求追溯矩阵》v1.1、《落码前置确认清单》v1.3（均在 `Doc/工程规范/`） |
| 配套索引 | 《地图生成文档索引与校验执行记录》（`Doc/地图生成/00-索引与校验执行记录.md`）：文档清单、脚本实跑结论、缺口清单 |
| 文档来源 | 自 `origin/doc/mapgen-integration` 提取并更新为 v1.3；上游 `Doc/地图生成/*`、`Doc/工程规范/*` 仍在该分支，本地 `main` 未合入，合入时一并带入 |

---

## 0. 增补说明

### 0.1 目的

把「UE5 扩散地图生成模块」的技术方案与配套工程规范，接到本项目已有的 V2 架构上，回答四个问题：

1. 这个模块**属于哪一侧**（客户端 / 服务端 / 离线管线），与 8 个微服务、现有客户端 Manager 的边界在哪；
2. 它的**输入输出**是什么，与 proto、MySQL、客户端结构体怎么对上；
3. CI、门禁、测试、验收、环境、打包、性能、风险、文档体系这些规范**落到仓库哪个位置、由谁执行**；
4. 与现有 Doc、V2 契约**冲突在哪、怎么迁移**。

### 0.2 明确不做的事（边界声明）

| # | 不做 | 原因 |
| --- | --- | --- |
| N-1 | 不修改概要设计「三、核心模块概要设计」3.1–3.9 的任何玩法内容（角色成长 / 技能 / 爬塔 / 共鸣 / 赛季 / 交易 / Steam 适配 / 辅助 / 战斗；可落地版为 3.1–3.8） | 玩法章节是需求基线，改动须走需求变更流程 |
| N-2 | 不修改 `Server/Common/proto/*.proto` | 8 份 proto 是 8 个服务共享的对外契约（`cosmetic.proto` 已补；`skill_resonance.proto`、`trading.proto` 已下线） |
| N-3 | 不修改 `DataLayer/MySQL/schema.sql` 表结构 | 与 Doc 同为 8 服务共享契约 |
| N-4 | 不新增第 9 个业务进程 | 运行时布局/战斗/掉落由 DS 承担；地图生成不新增 gRPC 业务服务，Python 只做离线生产与校验 |
| N-5 | 不改客户端 `TargetPlatforms`（当前 `Windows`） | 平台结论见 §5 C-11，需架构拍板后另行变更 |

本增补是**增量文档**：既有两份概要设计（可落地版 / 完整版）正文不改，仅在文末追加「增补索引」指向本文。凡本文与既有 Doc 表述不一致处，一律登记在 §5 冲突清单，不在正文里静默改写。

### 0.3 V2 基线摘要（本文引用的既有事实）

| 服务 | 端口 | 与地图生成的关系 |
| --- | --- | --- |
| TowerClimbService | 8003 | 下发层号、层类型、难度、怪物池/预算、进度与 Run 编排；**不生成布局** |
| SeasonService | 8005 | 赛季限定塔层 / 主题在赛季内启用（只影响内容配置，不影响几何算法） |
| AntiCheatService | 8008 | 抽样校验 **DS 上报**的层摘要（几何哈希 / 覆盖报告），不参与生成 |
| SteamService | 8007 | 排行榜层数来源；不参与生成 |
| CharacterGrowth / SkillSystem / ItemService（8004，D-V2-8004）/ CosmeticService（8006，D-V2-8006） | 8001/8002/8004/8006 | 不参与地图生成；8004 仅用于游戏内道具掉落入库，8006 只承载外观（不进布局与掉落权重） |

客户端既有入口：`Client/Source/EndlessTower/Private/Managers/TowerManager.cpp`（层进度与 `FFloorLayout`）、`NetworkManager.cpp`（gRPC 调用）、`EndlessTowerGameInstance`（生命周期）。

### 0.4 v1.1 权威模型决策（覆盖旧假设）

**决策**：DS 是运行时布局、战斗、掉落的唯一权威；客户端只负责输入、预测表现与渲染；Python core 只保留离线生产、门禁校验与 golden sample 生成。本文 v1.0 中“客户端 Python core 生成运行时布局”“单人无多人同图需求”“怪物列表双产出”等假设，自本节起全部废止。

| # | 旧假设（v1.0） | v1.1 结论 | 影响章节 |
| --- | --- | --- | --- |
| D-AUTH-1 | 运行时生成宿主是客户端 Python core | 运行时宿主是 DS；DS 用 C++ runtime core 加载/拼装布局，客户端不生成权威布局 | §1.1、§1.3、§1.4、§2.3、§2.4 |
| D-AUTH-2 | “当前玩法是单人爬塔，无多人同图需求” | 单人/2–4 人一律 DS；同 Run 同图；客户端不允许本地权威布局 | §1.4、§3.3 |
| D-AUTH-3 | 怪物点位由客户端 core 产出、服务端只给池 | 怪物点位由 DS 产出并复制；客户端只渲染 DS 生成的 Actor | §1.4、§3.3、C-04 |
| D-AUTH-4 | Python core 是运行时几何唯一真相源 | 离线几何唯一真相源仍是 Python core；运行时布局真相源是 DS 的 C++ runtime core/预烘焙 manifest | §1.2、§3.3、§4.6 |
| D-AUTH-5 | 反作弊抽样由客户端上报层摘要 | DS 上报检查点/布局摘要/战斗指标；客户端只提供 EAC 证明，不作为几何或战斗证据 | §1.4、§3.3 |
| D-AUTH-6 | 运行时依赖打包版 Python | DS 运行时不依赖 Python；Python 只进离线工具链/编辑器，C++ runtime core 随 DS 打包 | §4.5、§4.6 |

**跨文档已确认决策**：

| # | 决策 | 结论 | 影响 |
| --- | --- | --- | --- |
| D-V2-8004 | 8004 身份与技能共鸣归属 | **已确认（2026-12-21）**：8004 = ItemService，技能共鸣并入 8002，端口 8004 不变 | §1.4、§1.6、§4.6、M-03/M-15；详见《V2 服务边界文档》§2/§5 |
| D-15 | 周榜 ranked seed 数量与公示 | **已确认（2026-12-21）**：每座赛季无限塔每周 1 个 `ranked_seed`；公示种子公式/周标识/版本输入，**不公示布局惩罚权重** | §2.5、§3.5、§4.7；详见联机增补 §4.6/§4.7 |
| D-16 | 归一化影响范围 | **已确认（2026-12-21）**：只影响排序与展示；结算档位按原始层数；`effective_floor` 不改结算/掉落/成就 | §4.7、A-8；详见联机增补 §4.4/§4.6 |

**确定性生成落地方式**（A+B 组合）：

- **A. 固定塔全量预烘焙**：主线/DLC/赛季有限塔（6/8/10/12 层）由离线 Python core 全量预生成 manifest 与资产，随基础包/DLC/赛季包交付；DS 直接加载并校验 `sha256`。
- **B. 无限塔模块库 + DS 运行时拼装**：无限塔**不按层预烘焙**。离线 Python core 产出“层段模块库”（房间/走廊/机制模块及主题资产），DS 的 C++ runtime core 按 `run_seed` 从模块库做确定性选择、旋转与合法连接；每次新 Run 的 `run_id` 进入种子链，因此同队同图、重复挑战有变化。
- **C. C++ runtime core**：实现 RNG、模块选择、房间图、怪物布点、连通性/覆盖门禁；不实现扩散推理与复杂多边形布尔，这些只留在离线。Python core 不进 DS 运行时。

**golden sample 对齐**：离线 Python core 产出模块库 golden 与 canonical 样例（模块清单、端口、尺寸、权重、seed 派生、若干 run_seed 的拼装结果）；C++ runtime core 在 CI 中按同一 run_seed 重放并逐字段比对。RNG、模块选择、格点索引、排序必须逐位一致，浮点几何只来自预烘焙模块资产。详见 §2.5、§4.7、§6 M-13。

**契约影响**：本次不改 proto/schema，只改语义与实现边界。

| 契约 | 影响 | 处置 |
| --- | --- | --- |
| `Server/Common/proto/tower_climb.proto` | `GenerateFloor` 语义降级为参数/回执；客户端不再据此生成布局 | 不改字段；客户端调用处注释；M-03/M-04 |
| `Server/Common/proto/anti_cheat.proto` | 摘要上报方由客户端改为 DS | 复用现有字段；M-05 |
| 新增 `session.proto` / `item.proto`（联机增补） | DS 控制面/掉落结算需要；8004 已确认改名 ItemService | 由联机增补定义；8004 端口不变，迁移 M-V2-01–05；本文不新增 |
| `DataLayer/MySQL/schema.sql` | 不存几何/manifest；仅进度与审计 | 不改表结构 |
| 客户端 `FFloorLayout` | 增加只读 `FloorSeed/ThemeId/ManifestPath/LayoutDigest` | C++ 结构体扩展，不改 proto |
| 内容 manifest（`mapgen/1.0`） | 仍是 DS 加载与客户端表现的结构化契约 | schema 不变；DS 校验 sha256 |

受影响迁移项：M-03、M-04、M-05、M-13、M-14、M-15。

---

## 1. 模块定位与边界

### 1.1 四种运行形态（离线 / 编辑器 / DS 运行时 / 客户端装配）

| 形态 | 宿主 | 依赖来源 | 职责 | 时延要求 |
| --- | --- | --- | --- | --- |
| 离线生产 | 宿主 Python 3.11（venv） | 宿主环境 | 骨架、物理修复、材质扩散、矢量化、门禁、manifest 落盘 | 无 |
| 编辑器装配 | UE 编辑器内置 Python（3.11） | vendored（`Plugins/MapGenDiffusion/Content/Python/Libs`） | 导入 Landscape / 权重图 / 贴图 / 矢量，建材质实例族，布 Foliage，Commandlet 批处理 | 无 |
| 运行时生成 | **UE5 Dedicated Server（C++ runtime core）** | DS 内置（不依赖 Python） | 固定塔加载预烘焙 manifest；无限塔按 `run_seed` 从模块库做确定性拼装 → 连通性/覆盖门禁子集 → 复制给客户端 | 单层拼装 < 200 ms，装配 < 800 ms |
| 运行时装配（客户端） | 打包版客户端 | 随包资产 | **只消费 DS 下发的布局/实体**，做表现层装配；不生成权威布局 | 首帧可操作 < 1.5 s |

**结论**：离线与编辑器形态共享 `mapgen.core`；运行时布局真相源在 DS 的 C++ runtime core，**Python 不进入 DS 运行时**。客户端不运行 `MapGenRuntime` 生成布局，只做输入、预测表现与按 DS 数据装配。

### 1.2 七条硬边界

| # | 边界 | 判据 | 违约后果 |
| --- | --- | --- | --- |
| B-1 | 引擎内不做推理 | 编辑器与运行时均不加载扩散模型 | 打包体积与帧时间失控 |
| B-2 | 离线几何唯一真相源在 Python core；运行时布局真相源在 DS | 多边形布尔 / 偏移 / 简化只在离线 Python core 出现一次；运行时由 DS 的 C++ runtime core 加载/拼装，客户端不重算 | 两侧几何漂移，排查成本极高（RSK-013） |
| B-3 | core 零 UE 依赖 | core 不 import `unreal`；不在 import 期读文件系统 | 离线与运行时行为分叉 |
| B-4 | 随机唯一来源且跨语言一致 | 离线只用 `Rng`（SplitMix64 + FNV-1a）；DS C++ runtime core 实现同一算法并逐位对齐 golden sample；禁 `random` / `time` / `os.getpid` / 内置 `hash()` | 玩家重进同一层结果不一致 |
| B-5 | 样例即契约 | `Doc/地图生成/Samples/*.json` 可直接作为测试夹具 | 文档与实现漂移 |
| B-6 | 产物可回溯 | 每份资产带 manifest（模型、LoRA、seed、参数、sha256） | 无法复现、无法增量重生成 |
| B-7 | 客户端无布局权威 | 客户端只发输入、只渲染 DS 复制/下发的布局与实体；不得本地生成可作为战斗依据的几何 | 房主/客户端作弊、多人碰撞不一致 |

### 1.3 与客户端模块的接线

| 客户端既有模块 | 现状职责 | 接入后变化 | 改动性质 |
| --- | --- | --- | --- |
| `UTowerManager` | 持有 `FFloorLayout`、层进度 | 增加「层种子 / 主题 id / manifest 路径 / 模块库引用 / layout_digest」只读字段；布局来自 DS 复制/下发，不再由本地生成 | 结构体扩展（C++），不改 proto |
| `UNetworkManager` | gRPC 调用 `GenerateFloor` | 保留调用，语义降级为「取难度参数与校验回执」；布局改由 DS 网络复制 | 语义变更 |
| `UEndlessTowerGameMode` | 关卡流程 | 进入塔时等待 DS 的楼层就绪与布局快照，再触发表现层装配；删除 `MapGenRuntime.generate_floor` 调用 | 删除本地权威入口 |
| `UUIManager` | UI | 增加「等待 DS 层就绪 / 版本不一致 / 重连恢复」提示 | 新增状态 |
| `UCharacterManager` / `USkillManager` | 角色、技能 | 不参与布局；技能/属性快照由 DS 从 8001/8002/8004 聚合 | 只读 |
| 插件 `Plugins/MapGenDiffusion` | 不存在 | **仅离线/编辑器**：Python 包、vendored 依赖、`UMapGenRegion` 资产、Commandlet、golden 导出 | 不进 DS 运行时 |

**接线原则**：客户端只做三件事——发输入、按 DS 快照渲染、播放表现。几何、布点、怪物、掉落全部由 DS 权威产出；客户端不得出现第二套可作为战斗依据的生成逻辑（B-7）。

### 1.4 与 8 个服务的边界

| 事项 | 归属 | 说明 |
| --- | --- | --- |
| 层几何 / 通行域 / 墙带 | **DS（C++ runtime core / manifest loader）** | DS 加载预烘焙 manifest 或按 seed 拼装；客户端只按 DS 下发的布局装配 |
| 层类型 / 难度 / 推荐战力 | TowerClimbService | 8003 只给参数与进度，不做几何 |
| 层进度 / 断点续爬 | TowerClimbService + `player_tower_progress` | 以 DS 的 FloorCheckpoint 为准；与 manifest 无耦合 |
| 怪物 id / 点位 / AI | **DS** | 8003 给怪物池与预算；DS 决定点位、属性、AI；客户端只渲染 |
| 奖励 / 掉落 | **DS 判定 + ItemService 入库** | DS 产出掉落/拾取事件；8004 校验并写道具实例；客户端只显示 |
| 主题 spec / 语素库 | 离线内容管线 + 版本控制 | 离线生成；运行时随内容包/DS 构建交付，不放服务端配置表 |
| 反作弊 | AntiCheatService | **DS 上报**检查点/布局摘要/战斗指标；客户端只提供 EAC 证明，不作为几何/战斗证据 |

**架构决策（v1.1 已定）**：地图生成模块**不新增业务服务进程**。运行时权威全部在 DS：布局、怪物、战斗、掉落；8 个 gRPC 进程只做参数、进度、道具、赛季、榜单与审计。Python core 只在离线生产、门禁与 golden sample 校验中使用，**不进入 DS 运行时**。多人同图由 DS 权威复制保证，不再依赖“单人爬塔”假设。

### 1.5 依赖方向

```mermaid
flowchart LR
    subgraph Server["服务端（8 进程，V2 契约不变）"]
        TC["TowerClimb 8003<br/>参数 / 进度 / 结算"]
        AC["AntiCheat 8008<br/>赛后审计"]
        IT["ItemService 8004<br/>掉落入库"]
    end
    subgraph Runtime["实时层（非业务进程）"]
        DS["UE5 Dedicated Server<br/>C++ runtime core"]
        LOAD["Manifest Loader /<br/>Incremental Assembler"]
        REP["Replication<br/>布局 + 实体快照"]
    end
    subgraph Client["客户端 UE5.3（只做输入与表现）"]
        TM["UTowerManager<br/>只读布局引用"]
        NM["UNetworkManager"]
        SC["SceneAssembler<br/>按 DS 数据装配"]
    end
    subgraph Offline["离线生产（Python core）"]
        TS["TerrainSynth / TileDiffuser / Vectorizer / Gate"]
        GS["Golden Sample<br/>canonical manifest + digest"]
    end
    NM -->|"参数 / 进度"| TC
    TC -->|"RunConfig（seed/版本）"| DS
    DS --> LOAD
    LOAD --> REP
    REP -->|"布局/实体复制"| SC
    SC --> TM
    DS -->|"检查点 / 遥测"| AC
    DS -->|"掉落/拾取事件"| TC
    TC -->|"CommitRunDrops"| IT
    Offline -->|"manifest + 资产"| LOAD
    Offline --> GS
    GS -->|"CI 逐位对齐"| LOAD
```

### 1.6 联机会话、重连、掉落、反作弊职责边界（v1.3 维护）

| 事项 | 权威方 | 参与方 | 说明 |
| --- | --- | --- | --- |
| 队伍/匹配/开局 | 8003 TowerClimb | 客户端、8007（Steam 社交） | 8003 持有 Party/Run 状态；Steam Lobby 只做邀请 |
| 进票据 | 8003 签发，DS 校验 | 客户端、DS | HMAC + `run_id + steam_id + roster_hash` |
| 运行时布局 | **DS** | 客户端只读 | DS 加载/拼装并复制；客户端不生成权威布局 |
| 战斗/怪物/AI | **DS** | 客户端只发输入 | 伤害/命中/死亡只认 DS |
| 断线重连 | 8003 票据 + **DS 快照** | 客户端 | DS 保留 Pawn 与层状态；客户端不得指定恢复位置/状态 |
| 掉落判定 | **DS** | 客户端只显示/拾取 | `drop_uid` 由 DS 按种子派生 |
| 掉落入库 | 8004 ItemService | 8003 编排 | 8004 校验派生/可能集合/上限后幂等写入 |
| 层进度 | 8003 | DS 提供检查点 | 以 DS `FloorCheckpoint` 为准 |
| 排名/归一化 | 8005 | DS 上报输入、8008 审计 | 主榜用 `effective_floor`；周榜用 `ranked_seed`；种子不进分榜键 |
| 反作弊 | 8008 | **DS 上报**、客户端 EAC | 客户端摘要不再作为几何/战斗证据；周榜布局/种子不匹配直接拒绝 |

**边界原则**：DS 产出事实，8003 编排状态，8004 写道具，8005 写榜，8008 做审计；客户端只输入与表现。任何一方都不能越权写入他方数据。

---

## 2. 输入输出

### 2.1 离线生产（大地图分支）

| 项 | 内容 |
| --- | --- |
| 输入 | 区域 id（`KT_0127`）、范围框、主题 id + 版本、地类权重、道路密度、聚落数量、seed |
| 中间产物 | 高度场、岸线、水系、路网、地类分区、材质集（tileable）、weightmap、矢量、符号索引 |
| 输出 | `<RegionId>_height_<res>.png`、`<RegionId>_weight_<Layer>_<res>.png`、`<RegionId>_vectors.geojson`、`<RegionId>_symbols.json`、`<RegionId>_manifest.json` |
| 落点 | 仓库外资产生成后进 `Content/MapGen/Regions/<RegionId>/`；manifest 随资产，不入 MySQL |

### 2.2 编辑器装配

| 项 | 内容 |
| --- | --- |
| 输入 | manifest 路径 + 资产根 |
| 输出 | Landscape（分辨率/Z Scale 对齐）、`MI_<ThemeId>_<Surface>` 材质实例族、Foliage/ISM、Spline 道路、`UMapGenRegion` 资产 |
| 幂等键 | `manifest.sha256` + `RegionId`（重复执行不产生重复资产/重复 Foliage） |
| 失败处理 | 哈希不一致 → 重新生成源文件；导入后高程超出预期区间 → 阻断保存 |

### 2.3 运行时生成（塔层分支，DS 权威）

| 项 | 内容 |
| --- | --- |
| 宿主 | **UE5 Dedicated Server 的 C++ runtime core**；不加载 Python、不做扩散推理 |
| 输入 | `FloorPlanRequest`（tower_id、floor_index、branch_id、depth_ratio、area_target_m2、seed）+ `ThemeSpec` + DS 侧 `Rng`；固定塔直接用预烘焙 manifest |
| 输出 | `FloorInstance`（walkable / wall_band / monsters / vegetation / entrance / exit / issues）+ `layout_digest`，由 DS 复制/下发 |
| 生成策略 | 固定塔（6/8/10/12 层）：加载全量预烘焙 manifest 并校验 sha256；无限塔：**不预烘焙楼层**，按 `run_seed` 从预烘焙模块库做确定性拼装（整数/定点、合法端口连接、连通性/覆盖门禁子集） |
| 预算 | 加载/拼装 < 200 ms；场景装配 < 800 ms；整层可操作 < 1.5 s |
| 失败 | `retry_limit`（默认 3）内换派生种子重试；仍失败则该 Run FAILED；运行时门禁子集固定含连通性、覆盖、入口/出口可达 |
| 确定性 | 与 Python core 共用 golden sample；RNG、语素选择、格点索引、排序逐位一致；浮点几何只来自预烘焙资产 |

### 2.4 单层运行时跨模块时序（DS 权威）

```mermaid
sequenceDiagram
    participant P as 玩家客户端
    participant DS as Dedicated Server
    participant TC as TowerClimb 8003
    participant IT as ItemService 8004
    participant AC as AntiCheat 8008
    P->>DS: 输入（移动/技能/交互）
    DS->>TC: GetFloorParams(run_id, floor, tier, party_size)（DS 侧）
    TC-->>DS: 难度/怪物池/机制预算/floor_seed/版本
    DS->>DS: 固定塔加载 manifest；无限塔从模块库按 run_seed 拼装 + 门禁子集
    DS-->>P: 复制布局 + 实体快照 + layout_digest
    P->>P: 表现层装配（不生成权威布局）
    DS->>DS: 战斗/伤害/AI/掉落判定
    DS->>IT: （结算时）掉落/拾取事件
    DS->>TC: FloorCheckpoint（签名摘要）
    DS->>AC: 采样遥测（异步）
    DS-->>P: 表现结果
```

**关键约束**：客户端不再从 8003 取布局，也不本地生成布局；`GenerateFloor` 只用于参数/回执。DS 是布局、怪物、战斗、掉落的唯一权威，客户端只做输入与表现。

### 2.5 赛季无限塔在 DS 侧的确定性生成

```mermaid
flowchart LR
    A["8003 RunConfig<br/>season_id/tower_id/content_version/run_id/run_seed<br/>周榜：ranked_week/ranked_seed"] --> B["DS C++ runtime core<br/>按 run_seed/ranked_seed 从模块库选择/旋转/连接"]
    B --> C["连通性/覆盖/入口可达门禁"]
    C --> D["FloorInstance + layout_digest + layout_difficulty_index"]
    D --> E["网络复制：布局/怪物/实体"]
    E --> F["客户端：只读表现装配"]
```

| 组件 | 职责 | 约束 |
| --- | --- | --- |
| 固定塔预烘焙（离线 Python core） | 6/8/10/12 层全量 manifest + 资产 + sha256 + golden | Python 不进 DS；离线可重复 |
| 无限塔模块库（离线 Python core） | 房间/走廊/机制模块、端口定义、尺寸/权重、主题资产、canonical 样例 | 不做按层预烘焙；模块库版本化 |
| DS C++ runtime core | `Rng`（SplitMix64/FNV-1a）、模块选择、房间图、怪物布点、连通性/覆盖门禁 | 只做整数/定点；不实现扩散与复杂多边形布尔 |
| 客户端 | 按 DS 复制/下发的布局与实体做表现装配 | 不生成、不校验为权威；digest 仅告警 |

**为什么无限塔不预烘焙楼层**：普通模式每 Run 的 `run_id` 进入种子链，周榜模式每周的 `ranked_week` 进入种子链；若按层预烘焙，等于回到“全服同图”，与“重复挑战有变化”或“每周轮换”冲突。正确做法是预烘焙**可复用的模块库**，DS 在运行时按 `run_seed`/`ranked_seed` 做组合。

**重复挑战的随机范围**：

| 随 Run 变化（普通模式） | 不随 Run 变化 |
| --- | --- |
| 模块选择、旋转、连接顺序 | 塔主题、赛季、层数规则、Boss/精英节奏 |
| 房间尺寸/形态的具体组合 | 难度曲线、人数缩放、难度档倍率 |
| 怪物点位、怪物池内取样、精英/Boss 所在模块 | 怪物池预算、掉落表、奖励规则 |
| 环境词缀、宝箱/POI 位置（在预算内） | 模块库版本、内容版本、门禁规则 |

周榜模式：同一 `ranked_week` 内全服同图，重复挑战布局不变；周切换后 `ranked_seed` 变化，布局随之变化。**D-15 已确认**：每座塔每周只发布 1 个 `ranked_seed`，同周所有难度档/人数共用；对外公示种子公式与周标识，不公示布局惩罚权重。

**可复现边界**：普通模式同一 `run_id + run_seed`、周榜模式同一 `ranked_week + ranked_seed`，在 DS 重连、重放、审计时必须得到同一布局；普通模式新 Run 换 `run_id` → 新 `run_seed` → 新布局。客户端不持有可用于生成的种子，不能预生成或挑选布局。

**归一化输入**：`layout_difficulty_index` 的三项输入（`affix_count` / `layout_penalty` / `elite_ratio`）由 DS 从布局事实提取并随检查点上报；权重、钳制与排序口径由联机增补 §4.4/§4.6 的 D 方案定义，地图侧只负责产出事实，不决定权重。

**golden 对齐（DS 侧落地门槛）**：

1. Python core 生成模块库 golden：模块 ID/端口/尺寸/权重/主题、`Rng` 向量、若干 `run_seed` 与 `ranked_seed` 的期望拼装结果（canonical JSON + digest + `layout_difficulty_index`）。
2. C++ runtime core 在 CI 按同一 `run_seed`/`ranked_seed` 重放，输出 canonical JSON，逐字段比对；RNG、模块选择、整数索引、排序、枚举必须逐位一致。
3. 浮点几何只来自预烘焙模块资产，不参与运行时重算；确需浮点的字段必须列入显式 allowlist 并说明理由。
4. golden 与 `mapgen_version + content_version + module_pool_version` 绑定；任何公式/模块库/排序变更必须升版本并重生成，否则 CI 阻断。
5. DS 启动自检与每层 `layout_digest` 上报，供 8008 抽样与线上复盘；`layout_difficulty_index` 及三项输入随检查点上交 8005，用于主榜归一化复算。

---

## 3. 数据契约对齐

### 3.1 manifest 字段 → 消费方映射

> 本节表格适用于**固定塔 manifest**（全量预烘焙）。赛季无限塔不使用按层 manifest，改用“模块库契约 + canonical 拼装结果”；其消费方仍是 DS（权威）与客户端（只读表现）。

manifest（`schema: "mapgen/1.0"`）是生成与消费之间唯一结构化契约。

| manifest 字段 | DS（权威消费方） | 客户端（只读/表现） | 备注 |
| --- | --- | --- | --- |
| `schema` / `generator.version` | 读取器分派 | 同左，只读 | 未知 schema 抛 `ConfigError` |
| `theme.id` / `version` / `sha256` | 主题加载与校验 | 材质实例族 `MI_<ThemeId>_<Surface>` | sha256 不一致拒绝加载 |
| `tower.tower_id` / `tower_seed` / `floor_count` | 种子派生、塔入口、RunConfig | 塔入口 Actor | 塔 id 需与 proto 的层号体系解耦（proto 无 tower_id） |
| `tower.branch_plan` | 支线加载与进度映射 | 支线表现 | 支线层进度仍记在主层进度上 |
| `floors[].floor_seed` | 校验派生值 | `FMapGenFloorRef.Seed`（只读） | **必须**等于派生值（§3.5） |
| `floors[].depth_ratio` | 主题深度曲线输入 | — | 支线继承父层深度 |
| `floors[].entrance` / `exit` | 传送门/层间对齐权威 | 表现与对齐 | 与层间对齐门禁联动 |
| `floors[].monsters[]` | **布点/属性/AI 权威** | 只渲染 DS 生成的 Actor | 类型不一致见 §3.3 |
| `floors[].vegetation[]` | 生成碰撞无关装饰 | ISM/HISM（NoCollision） | 碰撞必须显式 NoCollision |
| `floors[].coverage_report` | 门禁回执 + 检查点摘要 | 可选 UI 提示 | 8008 赛后抽样；`max_uncovered_m2` 必须为 0 |
| `floors[].issues` | 降级/重试判定 | 错误提示 | blocking 即该层不可用 |
| `floors[].assets` | 加载/装配权威 | 按 DS 引用加载表现资产 | 塔层不应含 heightmap（C-07） |
| `floors[].sha256` | 增量重生成/一致性校验 | 缓存键 | 缓存键组成之一 |
| `world.*`（open_world） | Landscape、塔入口、道路/水体 | 表现 | **接口文档 §4 未定义该段**（C-08） |
| `meta.z_scale` / `grid_resolution_m` / `coordinate_space` | 坐标/网格权威 | 表现层对齐 | 与导入参数强绑定 |
| `meta.asset_root` | 资产根 | 资产根 | 固定 `Content/MapGen` |

> v1.1 口径：manifest 是 DS 的运行时输入与客户端的只读表现契约；客户端不再“消费 manifest 生成权威布局”。

### 3.2 资产契约（导入参数）

| 资产 | 格式 | 位深 | 色彩空间 | UE 导入设置 | 校验 |
| --- | --- | --- | --- | --- | --- |
| 高度图 | PNG 灰度 | 16 | 线性 | Landscape，Z Scale 取 `meta.z_scale` | 分辨率 ∈ {2017, 4033, 8129}；值域 [−256, 255.5] |
| 权重图 | PNG 灰度 | 8 | 线性 | Landscape Layer Blend 槽位 | **必须**与高度图同分辨率 |
| Base Color | PNG | 8 | sRGB | BC7 | 可平铺标记 + 接缝 ratio 门禁 |
| Normal | PNG | 8 | 线性 | Normalmap（BC5），DirectX 约定 | 光照方向全局统一 |
| Roughness | PNG 灰度 | 8 | 线性 | Masks | 或 RMA 打包 |
| 矢量 | GeoJSON | — | — | Spline / Decal | 自交 0、环闭合、`repair_topology` 已过 |
| 符号索引 | JSON | — | — | 地图交互 | `uv` 与 `world` 偏差 < 0.5 px（4096²） |

### 3.3 与 V2 proto 的字段映射（`tower_climb.proto`，不改）

| proto 字段 | 方向 | v1.1 映射 | 缺口 / 处置 |
| --- | --- | --- | --- |
| `GenerateFloorRequest.steam_id` | 旧 C→S | 单人旧接口保留；新链路改由 DS 用 `run_id` 取参数 | 客户端不再以此拿布局 |
| `GenerateFloorRequest.floor_number` | 旧 C→S | `floor_index`（统一 1-based） | 固定偏移约定 |
| `GenerateFloorRequest.player_tags` | 旧 C→S | 怪物池过滤提示；DS 最终决定 | 客户端输入不可作为权威 |
| `GenerateFloorResponse.floor_type` | 旧 S→C | DS 内部 `layer_type` 映射 | 两套枚举需映射表 |
| `GenerateFloorResponse.room_count` | 旧 S→C | DS 的 `PlanMetrics` / 预算 | 仅回执，客户端不据此生成 |
| `GenerateFloorResponse.difficulty` | 旧 S→C | 8003 难度参数；DS 应用 | 口径统一到难度表 |
| `GenerateFloorResponse.recommended_power` | 旧 S→C | 展示 | 不参与生成 |
| `GenerateFloorResponse.monster_ids` | 旧 S→C | DS 生成怪物实例并复制；客户端只渲染 | **类型冲突**：proto `uint32` vs manifest string；需 id 映射表 |
| `GenerateFloorResponse.item_ids` | 旧 S→C | DS 掉落判定 + 8004 入库；客户端只显示 | 彻底移除客户端道具权威 |

**结论**：`GenerateFloor` 仅保留“参数/回执/旧客户端兼容”语义；布局、怪物、战斗、掉落全部由 DS 权威产出并通过网络复制给客户端。客户端调用处必须注释“不得据此本地生成权威布局”，否则视为实现缺陷。**无限塔的 `run_seed/floor_seed` 只存在于 DS**，不通过 `GenerateFloor` 或复制层下发客户端。

### 3.4 与 `schema.sql` 的映射（不改表结构）

| 表 | 字段 | 与本模块关系 |
| --- | --- | --- |
| `player_tower_progress` | `current_floor` / `highest_floor` / `total_play_time` / `total_defeats` / `in_progress` | 层号与进度，**不存几何**；manifest 不落库 |
| `tower_run` / `season_floor_record` | `run_seed` / `ranked_week` / `ranked_seed` / `layout_difficulty_index` / `effective_floor` | 运行与排名审计；`run_seed`/`ranked_seed` 冻结但不进分榜键；主榜用 `effective_floor` 排序；不改表结构，仅新增列方案 |
| `player_cloud_saves` | 存档 blob | 可放"层缓存索引"（seed + sha256），不放几何本体 |
| `violation_records` | 违规记录 | 8008 审计 DS 上报的布局摘要/战斗指标异常时写入 |

**明确不做**：不新增 `climb_tower_level_config` 表（详细设计曾引用该表），配置改放 `Content/MapGen/Config/*.json`（C-05、M-07）。

### 3.5 种子派生（唯一公式，冻结）

接口文档与实现文档给出了两个不同公式（C-10）。本增补**冻结实现文档版本**，并由 DS 的 C++ runtime core 与 Python core 共同实现：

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
run_seed    = ranked_seed   # 周榜 Run 直接使用
```

- `tower_seed` 由主题与塔 id 决定，**与玩家无关**：同一座固定塔所有玩家看到同一套几何，支持离线全量预烘焙。
- 普通无限塔由 `season_id + content_version + run_id` 派生 `run_seed`，同队 4 人共享；**不掺入 `steam_id`/`party_size`/`tier`**，保证同队同图、单人与组队同层几何一致。
- 周榜无限塔由 `season_id + tower_id + content_version + module_pool_version + ranked_week` 派生 `ranked_seed`，全服同周同图；周内重复挑战布局不变，周切换后换新种子。**每塔每周仅 1 个种子**，不按 `tier`/`party_size` 派生（D-15）。
- **无限塔不按层预烘焙**：普通模式每 Run、周榜模式每周，层几何都由 DS 从模块库按 `run_seed` 拼装；预烘焙的只有模块库与固定塔。
- `run_seed`/`ranked_seed` **只用于生成、复现、审计与周榜校验，不进入任何分榜键**；主榜排名由 8005 用 `effective_floor` 归一化，结算档位仍按原始层数（D-16）。
- `steam_id` **不参与**任何布局种子派生，避免“每人每图”导致多人不一致与不可复现。
- DS 的 C++ runtime core 必须与 Python core 逐位一致；golden sample 覆盖 RNG 输出、模块选择、格点索引、canonical manifest 与周榜 seed，详见 §4.7。
- 该公式与官方样例的实测值不一致（见索引 §4.4），样例需重算后重新冻结。

### 3.6 命名与目录落点

| 对象 | 规范 | 仓库落点 |
| --- | --- | --- |
| 离线/编辑器插件 | `MapGenDiffusion`（仅编辑器与离线工具，不进 DS 运行时） | `Client/Plugins/MapGenDiffusion/` |
| C++ runtime core | `MapGenRuntime`（UE Runtime 模块，DS 与客户端共用；客户端只读） | `Client/Plugins/MapGenRuntime/Source/` 或 `Client/Source/EndlessTower/Private/MapGenRuntime/` |
| Python 包 | `mapgen`（唯一自有顶层包，离线/编辑器使用） | `Client/Plugins/MapGenDiffusion/Content/Python/mapgen/` |
| vendored 依赖 | numpy 1.26.4 / scipy 1.11.4 / shapely 2.0.6（cp311） | `.../Content/Python/Libs/` + `VENDOR_MANIFEST.json` |
| Golden 语料 | 输入矩阵 + canonical manifest + seed + digest | `Doc/地图生成/Golden/`（CI 读取，不随包） |
| RegionId | `KT_0127`（大区码 + 序号） | `Client/Content/MapGen/Regions/<RegionId>/` |
| 主题 | `<themeId>.v<version>.json` | `Client/Content/MapGen/Themes/` |
| 母材质 | `M_Terrain_Master` / `M_Parchment_Master` 全局唯一 | `Client/Content/MapGen/Master/` |
| 材质实例 | `MI_<ThemeId>_<Surface>` | `Client/Content/MapGen/Regions/<RegionId>/` 或 Master 下复用 |
| 离线工具 | `tools/*.py` | `Doc/地图生成/tools/`（文档侧，**不随包**） |

### 3.7 契约不完整项

接口文档 §4 的 manifest schema 与官方样例存在差异（缺 `world` 段、`world.tower_entrances`、`meta.crs`），样例的 `floor_seed` 也与公式不符。按"样例为准并同步修正接口文档"的规则，这两处属**必须在落码前修**的契约缺陷，详见索引 §4.4 与冲突 C-08 / C-09。

---

## 4. 工程质量体系接入

### 4.1 CI 流水线

| 流水线 | 触发 | 内容 | 仓库现状 | 落点 |
| --- | --- | --- | --- | --- |
| P0 提交期 | push | 静态检查（禁用随机源 / 内置 hash / 直连后端库）、UT、DT、RT、GT、覆盖率、性能烟测、内容规格门禁 A+B | **无 CI 配置**（`.gitee/` 只有 issue/PR 模板） | 需新增流水线配置（M-08） |
| P1 合并后 | merge | 全量测试、性能基准、C++/Python golden 一致性、整塔生成、内容规格阶段 C | 无 UE 机器 | 需一台常驻 UE 机器 |
| P2 夜间 | 02:00 | 整塔 6/8/10/12 层抽样 + 无限塔多 `run_seed` 拼装抽样 + 黄金样本 + 观感材料 | 无 | 依赖 P1 机器 |
| P3 发布前 | tag | 打包构建 + 打包版探测 | 无 | 与 Steam 发布流程合并 |

**硬约束**：P0 < 10 分钟；退出码不得恒为 0（`0/1/2/3/4/5` 语义见《CI 流水线设计》§5.3）。

### 4.2 门禁体系（几何 / 内容规格 / MP-08 / MP-09）

| 层 | 载体 | 数量 | 执行时机 | 是否进运行时 |
| --- | --- | --- | --- | --- |
| 几何 / 主题门禁 | `mapgen.core.Gate` 子类（连通性、覆盖、净宽、边界闭合、单层主题、跨层主题、接缝、层间对齐） | 8 类 | 生成后立即 | **仅连通性 + 覆盖** |
| 内容规格门禁 | `tools/validate_content_spec.py` + `content_spec_gates.json` | CS-A01–A17 / B01–B37 / C01–C02 共 56 条（样例实跑 54 通过 / 2 SKIP） | P0 跑 A+B，P1 跑 C | 否 |
| **MP-08 无限塔种子门禁** | CI + DS 启动自检 + golden 重放 | 模块库完整性/端口合法性；普通模式 `run_seed` 必含 `run_id`；周榜 `ranked_seed` 必含 `ranked_week`；同 Run/同周重放逐位一致；新 Run/新周必变；无限塔无按层预烘焙；DS 拼装预算；客户端无生成入口 | P0（库/种子/重放）+ DS 启动 | **是（拼装 + 门禁子集）** |
| **MP-09 排名归一化门禁** | 8005 单测 + CI golden + 影子对比 | D 方案三项输入齐全；`delta` 钳制在 ±10%；`effective_floor` 只影响排序展示；原始层数/结算/掉落不变；权重表版本化；周榜 `ranked_seed`/`layout_digest` 匹配 | P0（公式/边界）+ 联机增补 M8 影子 | 否（8005 离线/影子） |

> MP-08/MP-09 编号在仓库现有文档中未检索到独立定义，本文分别按“无限塔种子门禁”和“排名归一化门禁”登记；若上游门禁清单已有同名条目，以该清单为准并保持验收项一致。
>
> **跨文档关联**：战斗权威与技能/组合技结算门禁 **MP-10/MP-11** 定义在联机增补 §3.7.7（近战只由 DS 碰撞/i-frame 判定、远程与技能只由 DS 数值判定、回退 ≤200ms、组合技 2s 窗口/降级/掉线重算、8002 配置版本冻结）。它们不改变本文的几何/种子/归一化门禁，但 M-08 的 P0 集合需在 DS 权威切片接入后一并纳入 CI。

**SKIP 语义**：字段未回填 → SKIP，**SKIP ≠ 通过**；报告须给出"已启用门禁数 / SKIP 数"。当前校验器因缺门禁定义文件无法运行（索引 §4.1）。

### 4.3 测试五层

| 层 | 代号 | 断言强度 | 进 CI |
| --- | --- | --- | --- |
| 单元 | UT | 值与容差 | 是 |
| 确定性 | DT | 跨进程逐位一致 | 是 |
| 回归 | RT | 黄金样本哈希不变 | 是 |
| 门禁反例 | GT | 违规输入必被检出 | 是 |
| 双实现 | XH | Python core 与 DS C++ runtime core 逐位一致 | 是（需 UE 机器） |

用例前缀 12 个（RNG/GEO/MAN/THM/MRP/PLN/GDS/POP/GAT/EXP/UEP/CNT）。本模块测试覆盖 Python core、DS C++ runtime core 与 UE 表现装配；8 个 gRPC 业务进程仍无测试工程，不在本模块范围。

### 4.4 验收三级

功能（用例 + 清单）/ 质量（门禁指标 + 性能预算）/ 观感（盲评一致率）。观感盲评材料由 P2 夜间产出，评审人 ≥ 3 且至少 1 人非本项目成员；实现者不参与投票。

跨模块验收口径需与既有验收材料对齐：进入塔到可操作 ≤ 1.5 s（含装配）。v1.1 起 DS 加载/拼装预算 < 200 ms、装配 < 800 ms，不再使用 Python 运行时 1000 ms 预算（C-14 已关闭）。

### 4.5 环境与依赖

| 项 | 结论 | 依据 |
| --- | --- | --- |
| UE 版本 | 5.3 → 捆绑 Python 3.11 → wheel tag **cp311** | `Client/EndlessTower.uproject` `EngineAssociation: 5.3` |
| 宿主 Python | 3.11（与目标解释器一致，便于 DT/XH 比对） | 《环境搭建指南》 |
| 依赖版本 | numpy 1.26.4 / scipy 1.11.4 / shapely 2.0.6 | 与官方插件固定版本对齐，避免双份 numpy |
| 供给 | vendored 目录 + Additional Paths，**不用**官方插件 Intermediate | 后者不进版本控制、不进打包产物 |
| 当前宿主实况 | 上传的环境报告为 Win10 + Python 3.14.7 + numpy 2.5.5 + scipy 1.18.1 + shapely 缺失 | 与钉住版本不符，**不能**作为 U1–U4 结论（索引 §4.3） |

### 4.6 运行时与打包

| 项 | 要求 | 状态 |
| --- | --- | --- |
| DS C++ runtime core | 作为 UE Runtime 模块随 DS 构建；**不依赖 Python/numpy/shapely** | 待实现 |
| DS 启动自检 | 内容版本 / 固定塔 manifest 根 / 模块库版本 / 主题 spec / runtime core 版本 / 归一化权重表版本；缺失或不匹配拒绝开局 | 需实现 |
| 客户端运行时 | 不打包 `MapGenRuntime` 生成逻辑；只保留布局/资产加载与表现装配 | 待改造 |
| Python 打包 | 仅编辑器/离线工具链需要；**不进 DS 与正式客户端运行时** | 结论已定 |
| 固定塔内容包 | 6/8/10/12 层全量 manifest；带 `content_version` / `sha256` / `mapgen_version` | 待产出 |
| 无限塔模块库 | 模块/端口/尺寸/权重/主题资产 + `module_pool_version`；**不按层预烘焙** | 待产出 |
| 原生库 | DS 侧仅 UE/Steam/FMOD 依赖；无 Python 原生库 | 降低打包风险 |

### 4.7 性能基线与 golden 对齐

| 路径 | 预算 | 与既有文档的关系 |
| --- | --- | --- |
| DS 固定塔单层 manifest 加载 | < 200 ms | v1.1 新增 |
| DS 无限塔单层模块拼装（任意层） | < 200 ms | v1.3 修订，普通/周榜共用 |
| DS 单层场景装配 | < 800 ms | 与“进入塔到可操作 ≤ 1.5 s”对齐 |
| 离线单层几何生成 | < 200 ms（0.2 m 网格） | 离线，不占运行时 |
| 离线单层测地距离场 | < 50 ms | 离线 |
| 离线单层覆盖布点 | < 100 ms | 离线 |
| 离线单层全流程（宿主） | < 500 ms | 离线 |
| 整塔 10 层离线 | < 10 s | 不含扩散 |
| 单 Region（8×8 km） | 约 5 min（1025² 侵蚀）/ 约 30 min（4033²） | 离线 |

**Golden 对齐方式**：

1. Python core 产出两类 golden：
   - **固定塔**：6/8/10/12 层 canonical manifest、`floor_seed`、怪物格点、门禁结果、digest；
   - **无限塔**：模块库清单（模块 ID/端口/尺寸/权重/主题）、`Rng` 向量、若干 `run_seed` 与 `ranked_seed` 的期望拼装结果（canonical JSON + `layout_digest` + `layout_difficulty_index`）。**不产出按层 manifest**。
2. C++ runtime core 按同一批 `run_seed`/`ranked_seed` 重放，输出 canonical JSON；CI 逐字段比对。RNG、模块选择、整数索引、排序、枚举必须**逐位一致**；浮点几何字段只允许来自预烘焙模块资产，不参与运行时重算。
3. 覆盖矩阵必须包含：同 `run_seed` 重放一致、不同 `run_seed` 结果不同、同队 4 人同一结果、同 `ranked_week` 全服同图、不同 `ranked_week` 布局变化、模块库版本变更导致 golden 失配。
4. 任何 Python/C++ 差异都必须先判定：是实现 bug，还是不可比的浮点字段。后者须列入显式 allowlist，不得默认忽略。
5. golden 与 `mapgen_version + content_version + module_pool_version` 绑定；公式、模块库、排序规则变更必须升版本并重生成 golden，否则 CI 失败（MP-08）。
6. 固定塔额外校验 manifest `sha256`；DS 每层计算 `layout_digest` 并随检查点上报，供 8008 抽样与问题复盘；`layout_difficulty_index` 及三项输入随检查点上交 8005，用于主榜归一化复算（MP-09）。**D-15/D-16**：种子公式可对外公示，但归一化内部权重（含布局惩罚权重）不对外公示；归一化只影响排序/展示，结算档位按原始层数，golden 不覆盖结算口径。

### 4.8 风险

与本仓强相关的既有风险子集：RSK-001（打包 Python 不可用）、RSK-005（UE 机器单点）、RSK-013（双份几何）、RSK-023（主题改动致不可复现）、RSK-026（层间坐标漂移）、RSK-030（大地图规格缺失，已由 G-01 关闭）、RSK-034/035（符号库/母材质未产出）、RSK-036（需求遗漏）、RSK-037（运行时超预算）。

本轮新增风险（登记入册建议）：

| ID | 风险 | 概率 | 影响 | 响应 |
| --- | --- | --- | --- | --- |
| RSK-041 | DS C++ runtime core 与离线 Python core 形成两套几何（违反 B-2） | 高 | 高 | M-13 建立 golden 逐位对齐；C++ 不实现扩散与复杂布尔 |
| RSK-042 | DS/客户端随机源不一致，导致同层不同图 | 高 | 高 | 统一 SplitMix64/FNV-1a；M-03/M-13；禁 `std::random_device` |
| RSK-043 | manifest 契约（world 段 / 样例 seed）未修即落码，解析器与样例互斥 | 高 | 中 | C-08/C-09 落码前修复 |
| RSK-044 | 无 CI 配置与 UE 机器，P0/P1 无法执行，规范空转 | 高 | 中 | M-08 + RSK-005 缓解 |
| RSK-045 | golden 未覆盖普通/周榜拼装边界，线上出现同 seed 不同图 | 中 | 高 | golden 覆盖同 run_seed 重放、不同 run_seed、同队一致、同周同图、不同周变化；CI 阻断 |
| RSK-046 | DS 打包 C++ runtime core 失败或版本错配 | 中 | 高 | DS 启动自检；内容/模块库版本握手；M-15 |
| RSK-047 | 每 Run 布局不同导致主榜方差大 | 高 | 中 | D 方案归一化（±10%）+ 每周固定 `ranked_seed` 巅峰榜；不拆种子组 |
| RSK-048 | 模块库规模不足，重复挑战观感重复 | 中 | 中 | 提高模块数量/旋转/装饰变体；盲评；P2 多 run_seed 抽样 |
| RSK-049 | `run_seed`/`ranked_seed` 泄露导致挑图/重 roll | 中 | 高 | 种子只下发 DS；客户端不可见；run_id 服务端生成；周榜按周发布；开局频率限制 |
| RSK-050 | 重连/重放时重新拼装导致布局变化 | 中 | 高 | 种子随 Run 冻结；DS 保留楼层实例/快照；同 run/同周重放逐位一致 |
| RSK-051 | 归一化权重引发公平性争议或排序错误 | 中 | 中 | 权重与钳制写进 `difficulty_normalization_table_version`；MP-09 边界用例；展示原始层数 |
| RSK-052 | 周切换边界写入旧榜、归档重复或漏归档 | 中 | 高 | 周一 00:00 UTC 停写；30 分钟宽限；旧键只读；归档幂等；监控迟到写入 |

### 4.9 文档体系与追溯

`Doc/工程规范/09-文档体系总览.md` 是上传文档集的总览（22 份 + 21a/21b），与本仓 `Doc/` 目录结构（需求说明 / 概要设计 / 详细设计）**不一致**。处置：保留上传版作为"方法论与状态看板"，在本仓新增索引（`Doc/地图生成/00-索引与校验执行记录.md`）做双向往射，不合并两份总览（M-12）。

需求追溯：上传版矩阵的 33 条需求中，R-D01–R-D10、R-F01–R-F10、R-T01–R-T04、R-E01–R-E03 与本模块直接相关；本仓既有需求说明（`Doc/需求说明/`）未收录这些编号，追溯需以矩阵为准并在后续需求变更时补充映射（缺口 G-06）。

---

## 5. 与现有 Doc / V2 契约的冲突清单

> 判定标准：同一事实在两处有不同表述，或两处都实现了同一职责。**本轮不修改冲突源**（玩法章节、proto、schema），只登记与提出处置。
>
> **v1.1 状态**：C-01、C-02、C-04、C-14 已由“DS 唯一权威”决策关闭；联机增补中的 C-19（客户端为布局真相）同时废止。下表保留原冲突记录，处置列更新为 v1.1 结论。

| # | 冲突点 | 证据（位置） | 影响 | 处置建议 |
| --- | --- | --- | --- | --- |
| C-01 | 塔层生成职责三方重叠：概要设计说"PCG 集成至客户端、参数由服务器下发"；新方案说几何在 core（Python）；服务端 `TowerGenerator` 又实产出 `room_count` / `monster_ids` | 可落地版 §3.3.2；`01-设计方案` §2.2；`Server/Services/TowerClimb/src/TowerGenerator.cpp` | 同一层三种产出，必然不一致 | **v1.1 已定**：DS 为运行时布局唯一源；8003 只给参数；Python 只做离线（M-03/M-13） |
| C-02 | 服务端随机源不可复现：`std::random_device rd; rng_.seed(rd())` | `TowerGenerator.cpp` `Initialize()` | 与 B-4 / D-05 确定性硬冲突；同层重进结果不同 | **v1.1 已定**：统一 SplitMix64/FNV-1a；C++/Python 共用 golden（M-03/M-13） |
| C-03 | BOSS/精英节奏三套口径：可落地版"每 10 层精英、每 20 层 BOSS"；爬塔详细设计（优化版）"每 50 层 BOSS"；内容规格 CS-A09 要求每塔恰好 1 个 boss（10 层） | 可落地版 §3.3.2；详细设计（优化）§塔层配置；门禁清单 CS-A09 | 内容门禁会判"无尽塔"非法；层类型统计口径不一 | **v1.1 已定**：32 座有限塔（6/8/10/12）+ 赛季无限塔两种 `tower.kind`；有限塔 Boss 在末层，无限塔每 10 层 Boss、每 5 层精英 |
| C-04 | 怪物列表双产出：proto 返回 `monster_ids`，core 的 `MonsterPlacer` 也产点 | `tower_climb.proto` `GenerateFloorResponse`；`02-接口文档` §3.8 | 客户端可能出现"服务端给的怪"与"本地布的怪"两套 | **v1.1 已定**：8003 给池/预算，DS 布点并复制，客户端只渲染（M-03/M-13） |
| C-05 | 详细设计依赖 `climb_tower_level_config` 配表，`schema.sql` 无此表 | 详细设计 §3.2.2；`DataLayer/MySQL/schema.sql` | 按现表结构无法落地 | 不改 schema：配置外置为 JSON（M-07） |
| C-06 | manifest 是有限塔模型（`floor_count` + `branch_plan` + 每塔 1 boss），玩法是"无尽塔层" | `Samples/manifest_tower_floor.json`；需求说明 §塔层 | 无尽玩法无对应 manifest 结构 | **v1.3 已定**：有限塔（6/8/10/12）与赛季无限塔是两种 `tower.kind`；无限塔在塔定义中用 `floor_count=0`/`mode=INFINITE`，**不产出按层 manifest**，DS 从模块库按 `run_seed`/`ranked_seed` 拼装（A-1） |
| C-07 | 塔层 manifest 带 `heightmap`（`KT_0127_height_4033.png`），与"塔层无高程、恒定平面"冲突；且用大地图 RegionId 命名塔层资产 | `Samples/manifest_tower_floor.json` `floors[].assets`；`01-设计方案` §14.1 | 装配逻辑会尝试导入高度图；命名冲突 | 塔层 `assets` 去掉 `heightmap`/`weightmaps`，改 `floor_mesh` + `map_texture`（M-06） |
| C-08 | 接口文档 §4 未定义 `world` 段，但 open_world 样例含 `world` / `tower_entrances` / `meta.crs` | `02-接口文档` §4 vs `Samples/manifest_open_world.json` | 大地图 manifest 无正式契约 | 接口文档 §4 补 `world` 段（schema 升 1.1，向后兼容）（M-06） |
| C-09 | 样例 `floor_seed` 与文档派生公式不符（实算见索引 §4.4） | 样例 vs `03-实现文档` §2.3 | 按"必须等于派生值"的读取规则，官方样例会被判篡改，MAN-006/MAN-008 互斥 | 重算并重新冻结样例（M-06） |
| C-10 | 种子派生公式两处不同 | `02-接口文档` §3.1 `Rng(theme_id_hash ^ tower_index_hash)` vs `03-实现文档` §2.3 `SplitMix64(FNV1a(...))` | 实现者二选一，跨端不一致 | 冻结 §3.5 公式，接口文档同步（M-06） |
| C-11 | 平台范围不一致：`TargetPlatforms: Windows`、Build.cs 硬编码 Win64 Steam SDK；概要设计宣称 macOS/Linux/SteamOS/Steam Deck | `Client/EndlessTower.uproject`；`EndlessTower.Build.cs`；可落地版 §1.3 | 新模块只在 Windows 验证，跨平台结论无依据 | 平台决策与文档二选一（A-3）；本模块按 Win64 交付 |
| C-12 | 依赖版本不符：环境报告 numpy 2.5.5 / scipy 1.18.1（宿主 3.14.7）vs 文档钉住 1.26.4 / 1.11.4 / shapely 2.0.6 | `tools/host_baseline_env_report.json`；`03-实现文档` §2.2 | 按现环境落码会在 UE 内出现 ABI 风险 | 宿主切 3.11 venv + vendored cp311（M-09） |
| C-13 | 仓库无 `Samples/content_spec_gates.json`、无黄金样本、无 vendored 目录 | 仓库现状 | 校验器与 RT 无法执行，阶段 0 验收不成立 | 补门禁定义与样例（索引 G-05） |
| C-14 | 性能预算叠加：单层生成 1000 ms + 装配，vs "进入塔到可操作 ≤ 1.5 s" | `03-实现文档` §10；验收材料 §3 | 余量 0.5 s，装配稍慢即超 | **v1.1 已定**：取消 Python 运行时 1000 ms；DS 加载/拼装 < 200 ms + 装配 < 800 ms |
| C-15 | 无 CI 配置，规范无法执行；`.gitee/` 仅有模板 | 仓库现状；`Doc/工程规范/01` | P0/P1 空转，门禁不生效 | M-08 新增流水线配置 |
| C-16 | 本文 v1.0 的“客户端 Python runtime 生成布局”与 DS 权威冲突（本文编号，独立于联机增补） | 本文 v1.0 §1.1/§2.3；`ue_bridge.runtime` | 两套布局、多人碰撞不一致、可被客户端篡改 | v1.1 废止客户端运行时生成；Python 只做离线/编辑器；M-13/M-15 |
| C-17 | v1.0 的 A-2/A-5 仍为待拍板 | 本文 §7 A-2/A-5 | 种子是否按玩家分叉、怪物点位归属未定 | **v1.1 已关闭**：固定塔全服同图、普通无限塔按 Run、周榜按周；DS 布点 |
| C-18 | v1.1 曾提出“无限塔前 K 层预烘焙” | 本文 v1.1 §0.4/§2.5 | 与 per-run 种子冲突，回到全服同图 | **v1.3 已废止**：固定塔全量预烘焙；无限塔只预烘焙模块库，DS 按 `run_seed`/`ranked_seed` 拼装 |
| C-20 | v1.2 曾提出 `seed_group` 分榜 | 本文 v1.2 §3.5；联机增补 v1.2 §4.6 | 与“归一化主榜 + 周榜”决策冲突 | **v1.3 已废止**：取消 `seed_group`；主榜用 `effective_floor`，周榜用 `ranked_seed`；种子不进分榜键 |

---

## 6. 迁移点

| # | 迁移动作 | 涉及文件 | 前置 | 验收 |
| --- | --- | --- | --- | --- |
| M-01 | 新建插件骨架与 Python 包（`mapgen.core` 空实现 + `ue_bridge` 拆分） | `Client/Plugins/MapGenDiffusion/**` | 无 | 编辑器内 `import mapgen` 成功 |
| M-02 | 落 vendored 依赖（cp311）与 `VENDOR_MANIFEST.json` | 插件 `Content/Python/Libs/` | U1 确认（本仓 UE 5.3 → 3.11） | 探测脚本三包 `native_ok=true` |
| M-03 | 服务端 `TowerGenerator` 降级：确定性种子、只出层类型/难度/推荐战力/怪物池预算；布局由 DS 产出 | `Server/Services/TowerClimb/src/TowerGenerator.cpp`、`TowerClimbServiceImpl.cpp` | 不改 proto | 同层两次调用输出一致；DS 布局不被 8003 覆盖 |
| M-04 | 客户端 `FFloorLayout` 扩展只读字段（`FloorSeed` / `ThemeId` / `ManifestPath` / `LayoutDigest`），布局改由 DS 复制；删除 `MapGenRuntime.generate_floor` 调用 | `TowerManager.h/.cpp`、`GameMode` | M-13 | 客户端不再本地生成权威布局；重连按 DS 快照恢复 |
| M-05 | 反作弊摘要改由 DS 上报（层 sha256 + 覆盖报告 + 检查点）；客户端只提供 EAC 证明 | `NetworkManager`、DS、`anti_cheat.proto` **只读复用** | M-04 | DS 摘要可被 8008 接收；客户端伪造摘要无效 |
| M-06 | 契约修复：接口文档 §4 补 `world` 段、冻结 §3.5 种子公式、重算样例 seed、塔层 assets 去 heightmap | `Doc/地图生成/02`、`Samples/*` | 评审通过 | MAN-001–008 全绿；样例可直接做夹具 |
| M-07 | 层配置外置：`Content/MapGen/Config/floor_templates.json`（替代 `climb_tower_level_config` 表） | 新增 JSON + 服务端只读加载 | C-05 确认 | 服务端无表依赖即可启动 |
| M-08 | CI 接入：P0（Python UT/DT/RT/GT + 内容门禁 A/B + MP-08 种子/重放 + MP-09 归一化边界）、P1（XH + 整塔 + C++/Python golden 对齐） | 新增流水线配置（`.gitee/` 或迁移至支持 CI 的平台） | M-01/M-13 | P0 在 10 分钟内可跑；退出码分级生效；MP-08/MP-09 失败阻断 |
| M-09 | 开发环境统一：宿主 3.11 venv，`pip install -e` 插件 Python 包 | `Tools/.venv`（本地） | 无 | UT/DT 在宿主全绿 |
| M-10 | 打包验证：DS C++ runtime core + 预烘焙内容包 + 版本握手；客户端不打包 Python 生成逻辑 | DS 构建、`.uplugin`、项目设置 | M-13/M-14 | DS 无 Python 依赖跑通一层加载/拼装 |
| M-11 | 性能基线建立：固定基准机，回填 P-01–P-07 | `Doc/工程规范/07` | M-10 | 预算表有实测值 |
| M-12 | 文档对齐：新增索引与增补索引；两份总览建立映射，不合并 | 本文 + `Doc/地图生成/00` + 两份概要设计尾部 | 无 | 任一新读者可按索引找到全部文档 |
| M-13 | 实现 C++ runtime core（RNG、语素选择、房间图、怪物布点、连通性/覆盖门禁）并与 Python golden 逐位对齐 | `Client/Plugins/MapGenRuntime/**`、`Doc/地图生成/Golden/**`、CI | M-06、M-09 | golden 全绿；同一 seed 输出逐位一致 |
| M-14 | 固定塔全量预烘焙（6/8/10/12 层）+ 无限塔模块库产出；**无限塔不预烘焙楼层**，所有层由 DS 按 `run_seed`/`ranked_seed` 拼装 | 离线管线、内容包、DS loader | M-13 | 固定塔加载通过；普通多 run_seed 与周榜多 ranked_seed 拼装通过门禁与 MP-08 |
| M-15 | DS 权威接线：RunConfig 下发 `run_seed`/`ranked_week`/`ranked_seed`/版本；DS 生成/加载布局并复制；客户端只读；检查点带 `layout_digest` 与归一化输入 | DS、8003、客户端 `TowerManager`/`GameMode` | M-13/M-14 | 4 人同 Run 同图；周榜同周同图；客户端无法本地改布局 |
| M-16 | 周榜种子日历：按周一 00:00 UTC 预生成 `ranked_week/ranked_seed`，产出对应 golden；周切换/冻结/归档脚本 | 8003/8005 定时任务、`Doc/地图生成/Golden/**`、CI | M-14/M-15 | 连续 4 周切换无错；同周 golden 匹配；旧周只读 |

### 6.1 迁移顺序（与里程碑对齐）

1. **先契约后代码**：M-06（契约修复）→ M-01/M-02（骨架与依赖）→ M-09（环境）。
2. **先 DS core 后客户端**：M-13（C++ runtime core + golden）必须在 M-04/M-15 之前完成，否则客户端会重新长出本地布局逻辑。
3. **内容先预烘焙/建库**：M-14 在 M-15 前完成固定塔全量内容包与无限塔模块库，避免 DS 上线时无内容可加载；无限塔不产出按层 manifest。
4. **CI 尽早**：M-08 与 M-13 同期，golden 对齐与 MP-08/MP-09 是 DS 权威的前置门禁。
5. **周榜最后上线**：M-16 依赖 M-14/M-15 与归一化（MP-09）通过，避免主榜与周榜口径同时变更。
6. **打包验证不拖到最后**：M-10 在阶段 5 初即做；DS 无 Python 依赖是硬验收项。

---

## 7. 待拍板事项

| # | 事项 | 选项 | 状态 / 影响 |
| --- | --- | --- | --- |
| A-1 | "塔"的粒度：有限章节 vs 全局无限层 | 章节化 / 无限层 | **v1.1 已定**：32 座有限塔（6/8/10/12）+ 赛季无限塔两种 `tower.kind`；C-03/C-06 关闭 |
| A-2 | 几何是否按玩家分叉 | 全服同图 / 每人每层不同 / 按 Run / 按周 | **v1.3 已定**：固定塔全服同图；普通无限塔按 `run_id` 分叉、同队一致；周榜按 `ranked_week` 全服同图；不掺 `steam_id` |
| A-3 | 平台范围 | Win64 单平台 / 补 Linux-SteamOS 分支 | 仍待拍板；C-11、打包与验证成本 |
| A-4 | 运行时预算分配 | DS 加载/拼装 + 装配 / 旧 Python 1000 ms | **v1.1 已定**：DS < 200 ms + 装配 < 800 ms；取消 Python 运行时 |
| A-5 | 怪物点位权威方 | core 布点 / 服务端给点 | **v1.1 已定**：DS 布点；8003 只给池/预算；C-04 关闭 |
| A-6 | 大地图 manifest schema 升版 | 1.0 → 1.1 增可选 `world` 段 / 另立 | 仍待拍板；C-08、兼容矩阵 |
| A-7 | `seed_group` 语义 | 进入布局种子 / 仅排名分组 / 取消 | **v1.3 已废止**：取消 `seed_group`；主榜用 `effective_floor` 归一化，周榜用 `ranked_seed`；种子不进分榜键 |
| A-8 | 归一化 D 方案权重与影响 | 词缀/布局惩罚/精英比例 | **已确认（D-15/D-16）**：三项加权、钳制 ±10%；公示三项输入与钳制，不公示布局惩罚权重；只影响排序/展示，结算档位按原始层数；权重表版本化 |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：模块三层边界与依赖方向、输入输出与时序、manifest/proto/schema 三方契约映射、种子公式冻结、工程质量体系（CI/门禁/测试/验收/环境/打包/性能/风险/文档）落地表、15 条冲突、12 项迁移、6 项待拍板 | 架构 |
| v1.1 | 2026-12-21 | 权威模型修订：DS 为运行时布局/战斗/掉落唯一权威；客户端只做输入与表现；Python core 只保留离线生产与校验。新增 §0.4 决策、C++ runtime core + 预烘焙/增量方案、golden sample 对齐、C-16/C-17、M-13/M-14/M-15；关闭 A-1/A-2/A-4/A-5 与 C-01/C-02/C-03/C-04/C-14。未改 proto/schema | 架构 |
| v1.2 | 2026-12-21 | 无限塔改为 per-run 种子链（含 `run_id`），同队一致、重复挑战有变化；取消无限塔前 K 层预烘焙，固定塔仍全量预烘焙；DS 从模块库按 run 种子拼装；新增 `seed_group` 口径、MP-08 门禁、RSK-047–050；golden 改为模块库 + 多 run_seed 重放。未改 proto/schema | 架构 |
| v1.3 | 2026-12-21 | 取消 `seed_group` 分榜；主榜改为 D 方案归一化 `effective_floor`，周榜改为每周 `ranked_seed` 全服同图；新增 `ranked_seed` 种子链、MP-09 归一化门禁、M-16 周榜种子日历、RSK-051/052、C-20；更新 golden 与迁移。未改 proto/schema | 架构 |
| v1.4 | 2026-12-21 | **已确认 D-V2-8004**：8004 = ItemService，共鸣并入 8002，端口不变；§0.4 增加跨文档决策表；更新 §1.4/§1.6/契约影响与迁移引用。未改 proto/schema | 架构 |
| v1.5 | 2026-12-21 | **已确认 D-15/D-16**：每塔每周 1 个 `ranked_seed`，公示种子公式但不公示布局惩罚权重；归一化只影响排序/展示，结算档位按原始层数；更新 §0.4、§2.5、§3.5、§4.7、A-8。未改 proto/schema | 架构 |
| v1.6 | 2026-12-21 | §4.2 增加跨文档关联：战斗权威/技能结算门禁 MP-10/MP-11 定义在联机增补 §3.7.7，M-08 的 P0 集合在 DS 权威切片接入后纳入 CI。本文几何/种子/归一化门禁不变；未改 proto/schema | 架构 |
| v1.7 | 2026-12-21 | §0.3 服务表同步 **D-V2-8006**：8006 由 TradingService 改为 CosmeticService（Steam 外观库存与市场），外观不进布局与掉落权重。未改 proto/schema | 架构 |
| v1.8 | 2026-12-22 | 分支合并（integration/v2-merge）：并入 `doc/mapgen-integration` 的 §4.2 增量——内容规格门禁条数 55→56（增补 **CS-A17「层号自洽」**），并标注样例实跑 54 通过 / 2 SKIP；配套 `Doc/地图生成/tools/validate_content_spec.py`、`Doc/地图生成/Samples/content_spec_gates.json` 与样例随本次合并入库。其余章节沿用 v1.7。未改 proto/schema | 架构 |
| v1.9 | 2026-12-22 | 契约份数对齐（fix/contract-inventory）：§0 基线“8 份契约”与 §0.5 N-2“8 份 proto”改为**9 份**（`cosmetic.proto` 已补、`skill_resonance.proto` 已删除）；文档版本头由滞后的 v1.7 校正到 v1.9 | 架构 |
| v1.10 | 2026-12-24 | **契约份数回调为 8**：§0 基线与 §0.5 N-2 由 9 份改回 8 份，注明 `trading.proto` 已下线（交易能力 V2 不做） | 架构 |
