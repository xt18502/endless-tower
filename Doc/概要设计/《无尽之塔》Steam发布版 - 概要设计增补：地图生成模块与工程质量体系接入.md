# 《无尽之塔》Steam发布版 - 概要设计增补：地图生成模块与工程质量体系接入

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.1 |
| 日期 | 2026-12-21 |
| 状态 | 待评审 |
| 文档类型 | 概要设计增补（架构接线 + 契约对齐 + 工程规范落地） |
| 基线 | V2 服务边界：`Server/Common/proto` 8 份契约、`Server/Config/service_config.json` 8 进程（8001–8008）、`DataLayer/MySQL/schema.sql`、UE5.3 客户端（`Client/`） |
| 上游文档 | 《地图生成 01-设计方案》v1.3、《02-接口文档》v1.0、《03-实现文档》v1.2、《04-数据格式样例集》v1.0（均在 `Doc/地图生成/`）；《CI 流水线设计》v1.1、《自动校验门禁清单》v1.2、《测试规范与用例规格》v1.2、《验收标准与评审流程》v1.0、《环境搭建指南》v1.0、《运行时与打包指南》v1.1、《性能基线》v1.1、《风险登记册与版本管理规范》v1.0、《文档体系总览》v1.8、《需求追溯矩阵》v1.1、《落码前置确认清单》v1.3（均在 `Doc/工程规范/`） |
| 配套索引 | 《地图生成文档索引与校验执行记录》（`Doc/地图生成/00-索引与校验执行记录.md`）：文档清单、脚本实跑结论、缺口清单 |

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
| N-2 | 不修改 `Server/Common/proto/*.proto` | 8 份 proto 是 8 个服务共享的对外契约 |
| N-3 | 不修改 `DataLayer/MySQL/schema.sql` 表结构 | 与 Doc 同为 8 服务共享契约 |
| N-4 | 不新增第 9 个微服务进程 | 地图生成不承担在线业务，放客户端资产管线与离线工具链即可 |
| N-5 | 不改客户端 `TargetPlatforms`（当前 `Windows`） | 平台结论见 §5 C-11，需架构拍板后另行变更 |

本增补是**增量文档**：既有两份概要设计（可落地版 / 完整版）正文不改，仅在文末追加「增补索引」指向本文。凡本文与既有 Doc 表述不一致处，一律登记在 §5 冲突清单，不在正文里静默改写。

### 0.3 V2 基线摘要（本文引用的既有事实）

| 服务 | 端口 | 与地图生成的关系 |
| --- | --- | --- |
| TowerClimbService | 8003 | **唯一直接相关**：下发层号、层类型、难度、推荐战力、怪物/道具 id 列表 |
| SeasonService | 8005 | 赛季限定塔层 / 主题在赛季内启用（只影响内容配置，不影响几何算法） |
| AntiCheatService | 8008 | 可抽样校验客户端上报的层摘要（几何哈希 / 覆盖报告），不参与生成 |
| SteamService | 8007 | 排行榜层数来源；不参与生成 |
| CharacterGrowth / SkillSystem / SkillResonance / Trading | 8001/8002/8004/8006 | 不参与地图生成 |

客户端既有入口：`Client/Source/EndlessTower/Private/Managers/TowerManager.cpp`（层进度与 `FFloorLayout`）、`NetworkManager.cpp`（gRPC 调用）、`EndlessTowerGameInstance`（生命周期）。

---

## 1. 模块定位与边界

### 1.1 三种运行形态（同一份 core，三个宿主）

| 形态 | 宿主 | 依赖来源 | 职责 | 时延要求 |
| --- | --- | --- | --- | --- |
| 离线生产 | 宿主 Python 3.11（venv） | 宿主环境 | 骨架、物理修复、材质扩散、矢量化、门禁、manifest 落盘 | 无 |
| 编辑器装配 | UE 编辑器内置 Python（3.11） | vendored（`Plugins/MapGenDiffusion/Content/Python/Libs`） | 导入 Landscape / 权重图 / 贴图 / 矢量，建材质实例族，布 Foliage，Commandlet 批处理 | 无 |
| 运行时生成 | 打包版内置 Python（3.11，Interpreter 模式） | vendored（随包） | 塔层通行域生成 → 门禁子集 → 场景装配 | 单层 < 1000 ms |

**结论**：三种形态共享 `mapgen.core`（零 UE 依赖）与同一套测试；`ue_bridge` 按 `runtime` / `editor` 拆分，运行时路径禁止 import 编辑器模块。

### 1.2 六条硬边界

| # | 边界 | 判据 | 违约后果 |
| --- | --- | --- | --- |
| B-1 | 引擎内不做推理 | 编辑器与运行时均不加载扩散模型 | 打包体积与帧时间失控 |
| B-2 | 几何唯一真相源在 Python core | 多边形布尔 / 偏移 / 简化只出现一次；UE 侧不重算 | 两侧几何漂移，排查成本极高（RSK-013） |
| B-3 | core 零 UE 依赖 | core 不 import `unreal`；不在 import 期读文件系统 | 离线与运行时行为分叉 |
| B-4 | 随机唯一来源 | 只用 `Rng`（SplitMix64 + FNV-1a），禁 `random` / `time` / `os.getpid` / 内置 `hash()` | 玩家重进同一层结果不一致 |
| B-5 | 样例即契约 | `Doc/地图生成/Samples/*.json` 可直接作为测试夹具 | 文档与实现漂移 |
| B-6 | 产物可回溯 | 每份资产带 manifest（模型、LoRA、seed、参数、sha256） | 无法复现、无法增量重生成 |

### 1.3 与客户端模块的接线

| 客户端既有模块 | 现状职责 | 接入后变化 | 改动性质 |
| --- | --- | --- | --- |
| `UTowerManager` | 持有 `FFloorLayout`、层进度 | 增加「层种子 / 主题 id / manifest 路径」三个只读字段；生成结果不再来自服务端布局，而来自本地 core | 结构体扩展（C++），不改 proto |
| `UNetworkManager` | gRPC 调用 `GenerateFloor` | 保留调用，语义降级为「取难度参数与校验回执」 | 语义变更 |
| `UEndlessTowerGameMode` | 关卡流程 | 进入塔时触发 `MapGenRuntime.initialize/create_tower/generate_floor` | 新增调用点 |
| `UUIManager` | UI | 增加「层生成中 / 门禁降级」提示与重试入口 | 新增状态 |
| `UCharacterManager` / `USkillManager` | 角色、技能 | 不参与；仅通过 `player_tags` 影响怪物池过滤 | 只读 |
| 新插件 `Plugins/MapGenDiffusion` | 不存在 | 承载 Python 包、vendored 依赖、`UMapGenRegion` 资产类型、Commandlet | 新增 |

**接线原则**：客户端 C++ 只做三件事——触发、传参、消费结果。几何与布点全部在 Python core，避免 C++ 侧出现第二套生成逻辑（B-2）。

### 1.4 与 8 个服务的边界

| 事项 | 归属 | 说明 |
| --- | --- | --- |
| 层几何 / 通行域 / 墙带 | 客户端 core | 服务端不生成、不校验几何，只按层号给参数 |
| 层类型 / 难度 / 推荐战力 | TowerClimbService | 服务端权威，客户端只读 |
| 层进度 / 断点续爬 | TowerClimbService + `player_tower_progress` | 与 manifest 无耦合 |
| 怪物 id 列表 | **待定（C-04）** | 建议服务端给池、core 给点位；当前两处都产出，需拍板 |
| 奖励 / 掉落 | 既有奖励链（Trade/Season 相关） | core 不产出 item，保持服务端权威 |
| 主题 spec / 语素库 | 客户端 Content + 版本控制 | 不放服务端配置表（理由见 C-05） |
| 反作弊抽样 | AntiCheatService | 客户端上报层摘要（sha256 + 覆盖报告），服务端只比对 |

**架构决策（本轮建议，需评审确认）**：地图生成模块**不新增服务进程**，其"服务端成分"只有 TowerClimb 的参数下发与 AntiCheat 的抽样校验。若未来要做全服统一地图（多人同图），再评估是否新增服务——当前玩法是单人爬塔，无此需求。

### 1.5 依赖方向

```mermaid
flowchart LR
    subgraph Server["服务端（8 进程，V2 契约不变）"]
        TC["TowerClimb 8003"]
        AC["AntiCheat 8008"]
    end
    subgraph Client["客户端 UE5.3"]
        TM["UTowerManager"]
        NM["UNetworkManager"]
        RT["MapGenRuntime<br/>(ue_bridge.runtime)"]
        SC["SceneAssembler<br/>(ue_bridge.scene)"]
    end
    subgraph Core["mapgen.core（零 UE 依赖）"]
        PF["PlanefieldGenerator"]
        GD["GeodesicField / Populators"]
        GT["Gates"]
        MF["Manifest"]
    end
    subgraph Offline["离线生产"]
        TS["TerrainSynth / TileDiffuser / Vectorizer / Gate"]
    end
    NM -->|"GenerateFloor 参数"| TC
    TM --> RT
    RT --> PF & GD & GT & MF
    SC --> RT
    RT -->|"层摘要（可选）"| AC
    Offline -->|"manifest + 资产"| MF
    MF -->|"装配输入"| SC
```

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

### 2.3 运行时生成（塔层分支）

| 项 | 内容 |
| --- | --- |
| 输入 | `FloorPlanRequest`（tower_id、floor_index、branch_id、depth_ratio、area_target_m2、seed）+ `ThemeSpec` + `Rng` |
| 输出 | `FloorInstance`（walkable / wall_band / monsters / vegetation / entrance / exit / issues） |
| 预算 | 生成 < 1000 ms（不含 UE 装配）；门禁 ≤ 总预算 30% |
| 失败 | `retry_limit`（默认 3）内换派生种子重生成；仍失败抛 `ValidationError` 并附 issues；运行时门禁子集固定含连通性 |

### 2.4 单层运行时跨模块时序

```mermaid
sequenceDiagram
    participant P as 玩家
    participant GM as GameMode
    participant TM as UTowerManager
    participant NM as UNetworkManager
    participant TC as TowerClimb 8003
    participant RT as MapGenRuntime
    participant SC as SceneAssembler
    P->>GM: 进入下一层
    GM->>NM: GenerateFloor(steam_id, floor_number, player_tags)
    NM->>TC: gRPC
    TC-->>NM: floor_type / difficulty / recommended_power / room_count / monster_ids
    NM->>TM: 参数回执（不当作布局真相）
    TM->>RT: generate_floor(tower_id, floor_index, branch_id)
    RT->>RT: 派生 floor_seed → 生成 → 门禁子集
    RT-->>TM: FloorInstance + issues
    TM->>SC: build_floor / spawn_vegetation / spawn_monsters
    SC-->>P: 可操作
```

**关键约束**：服务端回执与本地几何不一致时，**以本地 core 为准**，服务端字段用于难度与进度口径；若要做一致性校验，只上报摘要，不回传几何（见 §3.3、C-04）。

---

## 3. 数据契约对齐

### 3.1 manifest 字段 → 消费方映射

manifest（`schema: "mapgen/1.0"`）是生成与消费之间唯一结构化契约。

| manifest 字段 | 客户端消费方 | 服务端 | 备注 |
| --- | --- | --- | --- |
| `schema` / `generator.version` | 读取器分派 | — | 未知 schema 抛 `ConfigError` |
| `theme.id` / `version` / `sha256` | 材质实例族 `MI_<ThemeId>_<Surface>`、`UMapGenRegion.ThemeId/ThemeVersion` | 仅 Season 内容配置引用 | sha256 不一致告警 |
| `tower.tower_id` / `tower_seed` / `floor_count` | 种子派生输入、塔入口 Actor | 不存储 | 塔 id 需与 proto 的层号体系解耦（proto 无 tower_id） |
| `tower.branch_plan` | 支线层生成 | 不存储 | 支线层进度仍记在主层进度上 |
| `floors[].floor_seed` | `FMapGenFloorRef.Seed` | — | **必须**等于派生值（§3.5） |
| `floors[].depth_ratio` | 主题深度曲线输入 | — | 支线继承父层深度 |
| `floors[].entrance` / `exit` | 传送门/层间对齐 | — | 与层间对齐门禁联动 |
| `floors[].monsters[]` | Spawner | `monster_ids` 仅作口径校验 | 类型不一致见 §3.3 |
| `floors[].vegetation[]` | ISM/HISM（NoCollision） | — | 碰撞必须显式 NoCollision |
| `floors[].coverage_report` | 门禁回执、可选上报 | AntiCheat 抽样 | `max_uncovered_m2` 必须为 0 |
| `floors[].issues` | 降级/重试判定 | — | blocking 即该层不可用 |
| `floors[].assets` | 资产引用（TSoftObjectPtr） | — | 塔层不应含 heightmap（C-07） |
| `floors[].sha256` | 增量重生成判定 | — | 缓存键组成之一 |
| `world.*`（open_world） | Landscape、塔入口、道路/水体 | — | **接口文档 §4 未定义该段**（C-08） |
| `meta.z_scale` / `grid_resolution_m` / `coordinate_space` | Landscape Z Scale、core 网格、坐标口径 | — | 与导入参数强绑定 |
| `meta.asset_root` | 资产根 | — | 固定 `Content/MapGen` |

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

| proto 字段 | 方向 | 映射到本模块 | 缺口 / 处置 |
| --- | --- | --- | --- |
| `GenerateFloorRequest.steam_id` | C→S | 种子派生的玩家维度输入 | 需与客户端约定一致（§3.5） |
| `GenerateFloorRequest.floor_number` | C→S | `floor_index`（注意 1-based 与 0-based） | 需固定偏移约定 |
| `GenerateFloorRequest.player_tags` | C→S | 怪物池过滤 / 主题覆盖 | **core 当前无此输入**：`content.monster_pool` 需支持按 tag 过滤，否则该字段空转 |
| `GenerateFloorResponse.floor_type` | S→C | `layer_type` 映射：`normal/elite/boss` ↔ `normal/branch/shop/mechanism/boss/teleport` | 两套枚举**不等价**，需映射表；`elite` 在新模型中是"精英怪比例"而非层类型 |
| `GenerateFloorResponse.room_count` | S→C | `PlanMetrics` 语素数 / 房间数 | 双重产出：建议服务端离线预算、客户端实测，仅作回执 |
| `GenerateFloorResponse.difficulty` | S→C | 主题 `power_index` / 怪物强度档 | 口径需统一到主题字段 |
| `GenerateFloorResponse.recommended_power` | S→C | 与 `powerscale` 展示 | 仅展示，不参与生成 |
| `GenerateFloorResponse.monster_ids` | S→C | `MonsterPoint.monster_id`（**string**） | **类型冲突**：proto 为 `uint32`；需 id 映射表（`frost_shambler` ↔ 数值 id） |
| `GenerateFloorResponse.item_ids` | S→C | core 不产出 | 保持服务端权威，core 不参与 |

**结论**：proto 不改的前提下，`GenerateFloor` 的定位应从"下发布局"降为"下发难度口径 + 校验回执"；布局真相来自本地 core。这一点必须写进客户端调用处注释，否则后续维护者会误以为服务端仍掌握布局。

### 3.4 与 `schema.sql` 的映射（不改表结构）

| 表 | 字段 | 与本模块关系 |
| --- | --- | --- |
| `player_tower_progress` | `current_floor` / `highest_floor` / `total_play_time` / `total_defeats` / `in_progress` | 层号与进度，**不存几何**；manifest 不落库 |
| `player_cloud_saves` | 存档 blob | 可放"层缓存索引"（seed + sha256），不放几何本体 |
| `violation_records` | 违规记录 | 反作弊抽样发现几何篡改时写入 |

**明确不做**：不新增 `climb_tower_level_config` 表（详细设计曾引用该表），配置改放 `Content/MapGen/Config/*.json`（C-05、M-07）。

### 3.5 种子派生（唯一公式，冻结）

接口文档与实现文档给出了两个不同公式（C-10）。本增补**冻结实现文档版本**并补上玩家维度，以适配 proto 现有字段：

```
tower_seed  = SplitMix64(FNV1a64(theme_id + "#" + tower_id))
floor_seed  = SplitMix64(FNV1a64(str(tower_seed) + "#floor#" + str(floor_index) + "#" + branch_id))
retry_seed  = SplitMix64(floor_seed XOR FNV1a64("retry#" + str(attempt)))
```

- `tower_seed` 由主题与塔 id 决定，**与玩家无关**：同一座塔所有玩家看到同一套几何（单人爬塔，无需按玩家分叉）。
- 若产品要求"每人每层不同"，则 `tower_seed` 需掺入 `steam_id`；这会与"全服地图一致"冲突，属产品决策，登记为待拍板项 A-2。
- `steam_id` 当前**不参与**派生，避免服务端回执与客户端生成出现两套种子源。
- 该公式与官方样例的实测值不一致（见索引 §4.4），样例需重算后重新冻结。

### 3.6 命名与目录落点

| 对象 | 规范 | 仓库落点 |
| --- | --- | --- |
| 插件 | `MapGenDiffusion` | `Client/Plugins/MapGenDiffusion/`（与 FMOD、Steamworks SDK 同级） |
| Python 包 | `mapgen`（唯一自有顶层包） | `Client/Plugins/MapGenDiffusion/Content/Python/mapgen/` |
| vendored 依赖 | numpy 1.26.4 / scipy 1.11.4 / shapely 2.0.6（cp311） | `.../Content/Python/Libs/` + `VENDOR_MANIFEST.json` |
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
| P1 合并后 | merge | 全量测试、性能基准、双宿主一致性、整塔生成、内容规格阶段 C | 无 UE 机器 | 需一台常驻 UE 机器 |
| P2 夜间 | 02:00 | 整塔 12 层 + 黄金样本 + 观感材料 | 无 | 依赖 P1 机器 |
| P3 发布前 | tag | 打包构建 + 打包版探测 | 无 | 与 Steam 发布流程合并 |

**硬约束**：P0 < 10 分钟；退出码不得恒为 0（`0/1/2/3/4/5` 语义见《CI 流水线设计》§5.3）。

### 4.2 两层门禁

| 层 | 载体 | 数量 | 执行时机 | 是否进运行时 |
| --- | --- | --- | --- | --- |
| 几何 / 主题门禁 | `mapgen.core.Gate` 子类（连通性、覆盖、净宽、边界闭合、单层主题、跨层主题、接缝、层间对齐） | 8 类 | 生成后立即 | **仅连通性 + 覆盖** |
| 内容规格门禁 | `tools/validate_content_spec.py` + `content_spec_gates.json` | CS-A01–A17 / B01–B37 / C01–C02 共 56 条（样例实跑 54 通过 / 2 SKIP） | P0 跑 A+B，P1 跑 C | 否 |

**SKIP 语义**：字段未回填 → SKIP，**SKIP ≠ 通过**；报告须给出"已启用门禁数 / SKIP 数"。当前校验器因缺门禁定义文件无法运行（索引 §4.1）。

### 4.3 测试五层

| 层 | 代号 | 断言强度 | 进 CI |
| --- | --- | --- | --- |
| 单元 | UT | 值与容差 | 是 |
| 确定性 | DT | 跨进程逐位一致 | 是 |
| 回归 | RT | 黄金样本哈希不变 | 是 |
| 门禁反例 | GT | 违规输入必被检出 | 是 |
| 双宿主 | XH | 宿主与 UE 逐位一致 | 是（需 UE 机器） |

用例前缀 12 个（RNG/GEO/MAN/THM/MRP/PLN/GDS/POP/GAT/EXP/UEP/CNT）。C++ 侧现有服务无测试工程，本模块的测试只覆盖 Python core 与 UE 侧装配，**不改变**服务端测试现状。

### 4.4 验收三级

功能（用例 + 清单）/ 质量（门禁指标 + 性能预算）/ 观感（盲评一致率）。观感盲评材料由 P2 夜间产出，评审人 ≥ 3 且至少 1 人非本项目成员；实现者不参与投票。

跨模块验收口径需与既有验收材料对齐：进入塔到可操作 ≤ 1.5 s（含装配），与本模块 1000 ms 生成预算叠加后**余量仅 0.5 s**（C-14）。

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
| Python 初始化模式 | **Interpreter**（默认 Evaluator 不嵌解释器） | 待实测 |
| 脚本进包 | `Plugins/MapGenDiffusion/Content/Python/` | 待实测 |
| 原生 DLL 进包 | `.uplugin` 声明 `RuntimeDependencies` | 待实测 |
| 启动自检 | 解释器 / numpy / 主题 spec 为致命项；scipy / shapely 可降级 | 需实现 |
| 降级路径 c | 仅当 U2 判定 Additional Paths 不生效时启用，须走决策重议 | 未触发 |

### 4.7 性能基线

| 路径 | 预算 | 与既有文档的关系 |
| --- | --- | --- |
| 单层几何生成 | < 200 ms（0.2 m 网格） | 新增 |
| 单层测地距离场 | < 50 ms | 新增 |
| 单层覆盖布点 | < 100 ms | 新增 |
| 单层全流程（宿主） | < 500 ms | 新增 |
| 单层运行时（UE Python） | < 1000 ms | 与"进入塔到可操作 ≤ 1.5 s"叠加（C-14） |
| 整塔 10 层离线 | < 10 s | 不含扩散 |
| 单 Region（8×8 km） | 约 5 min（1025² 侵蚀）/ 约 30 min（4033²） | 离线，不占运行时预算 |

所有实测列当前为空（P-01–P-07 冻结待外部输入），**不得**用宿主 Python 3.14 的数字当运行时基线。

### 4.8 风险

与本仓强相关的既有风险子集：RSK-001（打包 Python 不可用）、RSK-005（UE 机器单点）、RSK-013（双份几何）、RSK-023（主题改动致不可复现）、RSK-026（层间坐标漂移）、RSK-030（大地图规格缺失，已由 G-01 关闭）、RSK-034/035（符号库/母材质未产出）、RSK-036（需求遗漏）、RSK-037（运行时超预算）。

本轮新增风险（登记入册建议）：

| ID | 风险 | 概率 | 影响 | 响应 |
| --- | --- | --- | --- | --- |
| RSK-041 | 服务端 `TowerGenerator` 与 core 同时产出布局，形成第二套几何（违反 B-2） | 高 | 高 | 迁移点 M-03：服务端只给参数，布局由 core 产出 |
| RSK-042 | 服务端 `std::random_device` 与客户端确定性种子口径冲突，导致同层不同图 | 高 | 高 | M-03 同步替换随机源 |
| RSK-043 | manifest 契约（world 段 / 样例 seed）未修即落码，解析器与样例互斥 | 高 | 中 | C-08/C-09 落码前修复 |
| RSK-044 | 无 CI 配置与 UE 机器，P0/P1 无法执行，规范空转 | 高 | 中 | M-08 + RSK-005 缓解 |

### 4.9 文档体系与追溯

`Doc/工程规范/09-文档体系总览.md` 是上传文档集的总览（22 份 + 21a/21b），与本仓 `Doc/` 目录结构（需求说明 / 概要设计 / 详细设计）**不一致**。处置：保留上传版作为"方法论与状态看板"，在本仓新增索引（`Doc/地图生成/00-索引与校验执行记录.md`）做双向往射，不合并两份总览（M-12）。

需求追溯：上传版矩阵的 33 条需求中，R-D01–R-D10、R-F01–R-F10、R-T01–R-T04、R-E01–R-E03 与本模块直接相关；本仓既有需求说明（`Doc/需求说明/`）未收录这些编号，追溯需以矩阵为准并在后续需求变更时补充映射（缺口 G-06）。

---

## 5. 与现有 Doc / V2 契约的冲突清单

> 判定标准：同一事实在两处有不同表述，或两处都实现了同一职责。**本轮不修改冲突源**（玩法章节、proto、schema），只登记与提出处置。

| # | 冲突点 | 证据（位置） | 影响 | 处置建议 |
| --- | --- | --- | --- | --- |
| C-01 | 塔层生成职责三方重叠：概要设计说"PCG 集成至客户端、参数由服务器下发"；新方案说几何在 core（Python）；服务端 `TowerGenerator` 又实产出 `room_count` / `monster_ids` | 可落地版 §3.3.2；`01-设计方案` §2.2；`Server/Services/TowerClimb/src/TowerGenerator.cpp` | 同一层三种产出，必然不一致 | 以 core 为布局唯一源；服务端降级为参数决策器（M-03） |
| C-02 | 服务端随机源不可复现：`std::random_device rd; rng_.seed(rd())` | `TowerGenerator.cpp` `Initialize()` | 与 B-4 / D-05 确定性硬冲突；同层重进结果不同 | M-03 改确定性种子（不改 proto） |
| C-03 | BOSS/精英节奏三套口径：可落地版"每 10 层精英、每 20 层 BOSS"；爬塔详细设计（优化版）"每 50 层 BOSS"；内容规格 CS-A09 要求每塔恰好 1 个 boss（10 层） | 可落地版 §3.3.2；详细设计（优化）§塔层配置；门禁清单 CS-A09 | 内容门禁会判"无尽塔"非法；层类型统计口径不一 | 属玩法决策：明确"塔"= 有限 10 层还是全局无限层（A-1） |
| C-04 | 怪物列表双产出：proto 返回 `monster_ids`，core 的 `MonsterPlacer` 也产点 | `tower_climb.proto` `GenerateFloorResponse`；`02-接口文档` §3.8 | 客户端可能出现"服务端给的怪"与"本地布的怪"两套 | 服务端给池与数量预算，core 给点位与覆盖；proto 字段转回执（M-03/M-04） |
| C-05 | 详细设计依赖 `climb_tower_level_config` 配表，`schema.sql` 无此表 | 详细设计 §3.2.2；`DataLayer/MySQL/schema.sql` | 按现表结构无法落地 | 不改 schema：配置外置为 JSON（M-07） |
| C-06 | manifest 是有限塔模型（`floor_count` + `branch_plan` + 每塔 1 boss），玩法是"无尽塔层" | `Samples/manifest_tower_floor.json`；需求说明 §塔层 | 无尽玩法无对应 manifest 结构 | 定义"塔 = 一个有界章节（10 层 + 支线）"，无尽由多座塔串接（A-1） |
| C-07 | 塔层 manifest 带 `heightmap`（`KT_0127_height_4033.png`），与"塔层无高程、恒定平面"冲突；且用大地图 RegionId 命名塔层资产 | `Samples/manifest_tower_floor.json` `floors[].assets`；`01-设计方案` §14.1 | 装配逻辑会尝试导入高度图；命名冲突 | 塔层 `assets` 去掉 `heightmap`/`weightmaps`，改 `floor_mesh` + `map_texture`（M-06） |
| C-08 | 接口文档 §4 未定义 `world` 段，但 open_world 样例含 `world` / `tower_entrances` / `meta.crs` | `02-接口文档` §4 vs `Samples/manifest_open_world.json` | 大地图 manifest 无正式契约 | 接口文档 §4 补 `world` 段（schema 升 1.1，向后兼容）（M-06） |
| C-09 | 样例 `floor_seed` 与文档派生公式不符（实算见索引 §4.4） | 样例 vs `03-实现文档` §2.3 | 按"必须等于派生值"的读取规则，官方样例会被判篡改，MAN-006/MAN-008 互斥 | 重算并重新冻结样例（M-06） |
| C-10 | 种子派生公式两处不同 | `02-接口文档` §3.1 `Rng(theme_id_hash ^ tower_index_hash)` vs `03-实现文档` §2.3 `SplitMix64(FNV1a(...))` | 实现者二选一，跨端不一致 | 冻结 §3.5 公式，接口文档同步（M-06） |
| C-11 | 平台范围不一致：`TargetPlatforms: Windows`、Build.cs 硬编码 Win64 Steam SDK；概要设计宣称 macOS/Linux/SteamOS/Steam Deck | `Client/EndlessTower.uproject`；`EndlessTower.Build.cs`；可落地版 §1.3 | 新模块只在 Windows 验证，跨平台结论无依据 | 平台决策与文档二选一（A-3）；本模块按 Win64 交付 |
| C-12 | 依赖版本不符：环境报告 numpy 2.5.5 / scipy 1.18.1（宿主 3.14.7）vs 文档钉住 1.26.4 / 1.11.4 / shapely 2.0.6 | `tools/host_baseline_env_report.json`；`03-实现文档` §2.2 | 按现环境落码会在 UE 内出现 ABI 风险 | 宿主切 3.11 venv + vendored cp311（M-09） |
| C-13 | 仓库无 `Samples/content_spec_gates.json`、无黄金样本、无 vendored 目录 | 仓库现状 | 校验器与 RT 无法执行，阶段 0 验收不成立 | 补门禁定义与样例（索引 G-05） |
| C-14 | 性能预算叠加：单层生成 1000 ms + 装配，vs "进入塔到可操作 ≤ 1.5 s" | `03-实现文档` §10；验收材料 §3 | 余量 0.5 s，装配稍慢即超 | 运行时生成目标下调至 600 ms，或预生成相邻层（A-4） |
| C-15 | 无 CI 配置，规范无法执行；`.gitee/` 仅有模板 | 仓库现状；`Doc/工程规范/01` | P0/P1 空转，门禁不生效 | M-08 新增流水线配置 |

---

## 6. 迁移点

| # | 迁移动作 | 涉及文件 | 前置 | 验收 |
| --- | --- | --- | --- | --- |
| M-01 | 新建插件骨架与 Python 包（`mapgen.core` 空实现 + `ue_bridge` 拆分） | `Client/Plugins/MapGenDiffusion/**` | 无 | 编辑器内 `import mapgen` 成功 |
| M-02 | 落 vendored 依赖（cp311）与 `VENDOR_MANIFEST.json` | 插件 `Content/Python/Libs/` | U1 确认（本仓 UE 5.3 → 3.11） | 探测脚本三包 `native_ok=true` |
| M-03 | 服务端 `TowerGenerator` 降级：确定性种子、只出层类型/难度/推荐战力/怪物池预算；布局不再下发 | `Server/Services/TowerClimb/src/TowerGenerator.cpp`、`TowerClimbServiceImpl.cpp` | 不改 proto | 同层两次调用输出一致；客户端布局不被覆盖 |
| M-04 | 客户端 `FFloorLayout` 扩展只读字段（`FloorSeed` / `ThemeId` / `ManifestPath`），生成入口切到 `MapGenRuntime` | `TowerManager.h/.cpp`、`GameMode` | M-01 | 进入塔可生成并装配一层 |
| M-05 | 反作弊抽样上报（层 sha256 + 覆盖报告） | `NetworkManager`、`anti_cheat.proto` **只读复用** | M-04 | 抽样字段可被服务端接收（字段复用，不改契约） |
| M-06 | 契约修复：接口文档 §4 补 `world` 段、冻结 §3.5 种子公式、重算样例 seed、塔层 assets 去 heightmap | `Doc/地图生成/02`、`Samples/*` | 评审通过 | MAN-001–008 全绿；样例可直接做夹具 |
| M-07 | 层配置外置：`Content/MapGen/Config/floor_templates.json`（替代 `climb_tower_level_config` 表） | 新增 JSON + 服务端只读加载 | C-05 确认 | 服务端无表依赖即可启动 |
| M-08 | CI 接入：P0（Python UT/DT/RT/GT + 内容门禁 A/B）、P1（XH + 整塔） | 新增流水线配置（`.gitee/` 或迁移至支持 CI 的平台） | M-01 | P0 在 10 分钟内可跑；退出码分级生效 |
| M-09 | 开发环境统一：宿主 3.11 venv，`pip install -e` 插件 Python 包 | `Tools/.venv`（本地） | 无 | UT/DT 在宿主全绿 |
| M-10 | 打包验证：Interpreter 模式 + `RuntimeDependencies` + 启动自检 | `.uplugin`、项目设置 | M-02 | 打包版内跑通一层生成 |
| M-11 | 性能基线建立：固定基准机，回填 P-01–P-07 | `Doc/工程规范/07` | M-10 | 预算表有实测值 |
| M-12 | 文档对齐：新增索引与增补索引；两份总览建立映射，不合并 | 本文 + `Doc/地图生成/00` + 两份概要设计尾部 | 无 | 任一新读者可按索引找到全部文档 |

### 6.1 迁移顺序（与里程碑对齐）

1. **先契约后代码**：M-06（契约修复）→ M-01/M-02（骨架与依赖）→ M-09（环境）。
2. **服务端先降级**：M-03 必须在客户端接入（M-04）之前完成，否则两套布局并存期会污染黄金样本。
3. **CI 尽早**：M-08 与 M-01 同期，避免"先写后补门禁"。
4. **打包验证不拖到最后**：M-10 在阶段 5 初即做，U2/U3b 结论决定是否需要降级路径 c。

---

## 7. 待拍板事项

| # | 事项 | 选项 | 影响 |
| --- | --- | --- | --- |
| A-1 | "塔"的粒度：有限 10 层章节 vs 全局无限层 | 章节化（推荐，匹配 manifest）/ 无限层（需扩 manifest 与门禁） | C-03、C-06 |
| A-2 | 几何是否按玩家分叉 | 全服同图（推荐）/ 每人每层不同 | §3.5 种子公式 |
| A-3 | 平台范围 | Win64 单平台（与代码一致）/ 补 Linux-SteamOS 分支 | C-11、打包与验证成本 |
| A-4 | 运行时预算分配 | 生成 600 ms + 装配 900 ms / 维持 1000 ms 并接受超时重试 | C-14 |
| A-5 | 怪物点位权威方 | core 布点、服务端只给池（推荐）/ 服务端给点、core 只装配 | C-04 |
| A-6 | 大地图 manifest schema 升版 | 1.0 → 1.1 增可选 `world` 段（推荐）/ 另立 `mapgen.world/1.0` | C-08、兼容矩阵 |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：模块三层边界与依赖方向、输入输出与时序、manifest/proto/schema 三方契约映射、种子公式冻结、工程质量体系（CI/门禁/测试/验收/环境/打包/性能/风险/文档）落地表、15 条冲突、12 项迁移、6 项待拍板 | 架构 |
| v1.1 | 2026-12-22 | §4.2 内容规格门禁条数 55→56（增补 CS-A17「层号自洽」），并标注样例实跑 54 通过 / 2 SKIP；其余章节未改 | 架构 |
