# 《无尽之塔》Steam发布版 - 服务架构与模块边界设计文档

> 文档定位：本文件是「技术落地」系列文档的第 1 篇，把概要设计中的分层描述落到**可执行的进程、目录、端口、依赖方向与权威边界**上。需求说明与玩法规则不在本文范围内（见 `Doc/需求说明/` 与各模块详细设计），本文只回答“代码怎么组织、边界怎么划、谁说话算数”。

## 一、文档约定与基线

### 1.1 四份基线的关系

| 基线 | 位置 | 权威性 | 说明 |
| --- | --- | --- | --- |
| 需求 / 玩法规则 | `Doc/需求说明/`、`Doc/详细设计/`（各模块） | 需求权威 | 本文不改动，也不再重复描述玩法数值 |
| 系统分层与模块职责 | `Doc/概要设计/` | 概念权威 | 本文在其基础上补充工程实现约束，冲突处以本文为准并已在概要设计中登记修订 |
| 数据结构（DDL） | `DataLayer/MySQL/schema.sql` | **数据权威** | 任何文档、代码中的表名/字段若与之不符，一律以 schema 为准 |
| 服务契约 | `Server/Common/proto/*.proto` | **接口权威** | 代码与文档不得自行发明 RPC；缺契约先改 proto 再改代码 |

### 1.2 本文档解决的问题

当前仓库「可读、可评审、不可构建」，根因不是业务逻辑，而是缺少工程契约：

1. 没有进程入口（`Server/Services/*/src` 下无 `main`），CMake 只 `add_executable` 了业务 `.cpp`；
2. 没有 proto 生成环节，`Server/CMakeLists.txt` 未调用 `protoc`，`*.pb.cc` 不在仓库也不生成；
3. 模块边界只写在概要设计里（“服务器层 / 数据层”），没有落到「哪个服务写哪张表、哪个服务能调哪个服务」；
4. 8 个服务的端口、依赖、配置在 3 个地方各写一遍（`CommonDef.h`、`service_config.json`、`ServiceClient.cpp`），且互不读取。

本文给出可校验的边界规则，后续《服务间调用与 proto 契约》《数据模型与持久化策略》《构建与依赖清单》《部署方案》《第一阶段骨架打通实施计划》均以本文为纲。

## 二、进程与部署单元

### 2.1 一个服务 = 一个进程 = 一个 gRPC Server

不采用“一个进程内跑 8 个 gRPC Server”的做法，也不采用单进程多线程共享内存调用的做法。理由：

- 概要设计的“独立可扩展、单服务故障不扩散”只有在独立进程下才成立；
- 各服务依赖的数据源不同（见 2.3），合并进程会让一个服务持有全部连接池；
- 第一阶段验收标准就是“8 个进程各自能起来”，进程拆分是验收载体。

### 2.2 进程清单（与 `service_config.json` 一致，不得再改动端口）

| # | 服务 | 可执行文件 | 端口 | 拥有数据 | 依赖中间件 |
| --- | --- | --- | --- | --- | --- |
| 1 | CharacterGrowthService 角色成长 | `CharacterGrowthService` | 8001 | `player_character` | MySQL、Redis |
| 2 | SkillSystemService 技能体系 | `SkillSystemService` | 8002 | `player_skills`、`player_proficiency` | MySQL、Redis |
| 3 | TowerClimbService 爬塔玩法 | `TowerClimbService` | 8003 | `player_tower_progress` | MySQL、Redis |
| 4 | SkillResonanceService 技能共鸣 | `SkillResonanceService` | 8004 | `player_resonance` | MySQL、Redis |
| 5 | SeasonService 赛季制 | `SeasonService` | 8005 | `season_tasks`、`steam_leaderboards`（榜单读模型） | MySQL、Redis |
| 6 | TradingService 自由交易 | `TradingService` | 8006 | `trade_listings`、`trade_history` | MySQL、Redis |
| 7 | SteamService Steam 平台适配 | `SteamService` | 8007 | `player_achievements`、`steam_leaderboards`、`player_cloud_saves` | MySQL、Redis |
| 8 | AntiCheatService 反作弊 | `AntiCheatService` | 8008 | `player_anti_cheat_status`、`violation_records` | MySQL、Redis |

补充约定：

- 端口号三处来源的**唯一真值**是 `Server/Config/service_config.json`；`Server/Common/include/CommonDef.h` 的 `ServicePort` 只作编译期默认值（配置缺失时兜底），`ServiceClient.cpp` 中的硬编码地址必须改为读配置。
- `steam_leaderboards` 存在两个写入方（Season 的“爬塔层数榜”与 Steam 的“Steam 全球榜同步”），这是当前设计的唯一双写表。**结论**：该表归 SteamService 所有，SeasonService 只通过 gRPC 调 `SteamService.UpdateLeaderboard`，不得直写（详见《数据模型与持久化策略》表归属矩阵）。
- `config` 中的 `dependencies` 字段用于启动自检顺序（阶段 1 仅打日志告警，不阻塞启动），不是为了自动拉起中间件。

### 2.3 进程的启动依赖与失败语义

```
MySQL / Redis (必须可达)
        |
        v
Common 基础设施初始化（Logger → Config → DB Pool → Redis Pool → ServiceClient）
        |
        v
业务 Service 注册 + gRPC Server 监听
```

失败语义（阶段 1 验收即按此判定）：

| 场景 | 语义 | 退出码 |
| --- | --- | --- |
| 配置文件缺失 / JSON 解析失败 | 致命，立即退出 | 2 |
| 日志目录不可写 | 致命，立即退出 | 3 |
| MySQL 连接失败 | 致命，立即退出（业务服务无 MySQL 不可用） | 4 |
| Redis 连接失败 | 致命，立即退出（缓存与锁是正确性依赖，不是纯加速） | 5 |
| 端口占用 / 监听失败 | 致命，立即退出 | 6 |
| 下游服务不可达 | 非致命，该次 RPC 返回 `SERVICE_UNAVAILABLE`，进程保持存活 | — |

“Redis 挂了也应当能服务”是常见但危险的假设：交易锁、幂等键、排行榜都在 Redis 上，阶段 1 明确采用 fail-fast。

## 三、分层与目录边界

### 3.1 服务端分层

```
Server/
├── CMakeLists.txt              # 顶层：工具链、依赖、公共函数 et_add_service()
├── CMakePresets.json           # 构建预设（新增）
├── vcpkg.json                  # 依赖清单（新增）
├── Config/
│   ├── service_config.json     # 唯一配置真值
│   └── service_config.dev.json # 本地开发覆盖（新增，不入生产）
├── Common/
│   ├── include/                # 基础设施头文件（不得出现业务实体）
│   ├── src/                    # 基础设施实现
│   └── proto/                  # 8 份服务契约（唯一来源）
└── Services/<Service>/
    ├── include/                # 仅本服务可见的头文件
    ├── src/
    │   ├── main.cpp            # 进程入口（新增，8 份）
    │   ├── <Service>ServiceImpl.cpp
    │   └── <Manager>.cpp
    └── CMakeLists.txt
```

### 3.2 依赖方向规则（可评审、可 grep 校验）

| 规则 | 内容 | 违反示例 |
| --- | --- | --- |
| R1 | `Common` 只能依赖第三方库，**不得** include 任何 `Services/` 下的头文件 | `Logger.h` 引用 `PlayerCharacterData` |
| R2 | 服务之间**不得** include 对方的头文件，只能通过生成后的 gRPC stub 调用 | `TowerClimb` 直接 include `CharacterGrowthHandler.h` |
| R3 | 服务**不得**直连其他服务的数据库表做写操作；跨服务写必须走 RPC | Trading 直写 `player_character` |
| R4 | 一个服务只允许拥有 1 个 gRPC 端口，不得在服务内再起 HTTP 端口（监控端点除外） | — |
| R5 | proto 中的 `package` 与文件名一致；跨服务消息不复用 | 在 8 个 proto 里各定义一份 `PlayerInfo` |
| R6 | 客户端不得依赖服务内部数据结构，只依赖 proto 契约 | 客户端解析 MySQL 字段名 |

R2 的工程实现方式：`et_proto_library(<Service>Proto ...)` 生成静态库，服务 `target_link_libraries(<Service>Service PRIVATE Common <Service>Proto)`；需要调用下游时再额外链接下游 proto 库（例如 TowerClimb 链接 CharacterGrowthProto + AntiCheatProto），依赖关系在 CMake 里显式可见，评审时一眼可查。

### 3.3 客户端边界（Win64 唯一目标平台）

- 客户端 `Client/Source/EndlessTower` 通过 `NetworkManager` 以 gRPC 访问服务端；`Client/EndlessTower.uproject` 的 `TargetPlatforms` 为 `["Windows"]`，`Build.cs` 用 `$(ProjectDir)` 硬编码 Steam SDK 路径。**结论**：阶段 1~2 不追求客户端跨平台，MacOS/Linux（SteamOS）作为后续独立立项，概要设计中“Mac/Linux 同步适配”在技术层面暂不实现。
- 客户端**不直连数据库、不直连 Redis**；本地存档只作为离线降级（见概要设计“离线玩法模块”），联网后以服务器数据为准。
- 阶段 1 客户端不纳入“骨架打通”验收，仅要求 `NetworkManager` 的接口签名与 proto 对齐，避免后续返工。

## 四、服务职责边界（谁负责什么、谁不许做什么）

### 4.1 边界表

| 服务 | 职责（必须做） | 明确不做（避免职责扩散） |
| --- | --- | --- |
| CharacterGrowth | 基础等级/巅峰等级、经验与塔之心核消耗、属性点分配与重置、角色快照查询 | 不计算技能伤害、不判定通关、不发放道具 |
| SkillSystem | 技能库、装备/卸下、技能升级、熟练度与上限（受塔层进度约束） | 不判定共鸣（调 SkillResonance）、不写塔层进度 |
| TowerClimb | 塔层生成参数、楼层推进、断点续爬、通关结算（经验/道具的**发放决策**） | 不直接改角色等级（调 CharacterGrowth）、不做战斗逐帧判定 |
| SkillResonance | 共鸣规则匹配、共鸣图鉴解锁、常驻增益计算 | 不读技能库明细（由调用方传入标签），不写技能表 |
| Season | 赛季周期、赛季任务、赛季榜单、赛季重置编排 | 不直接批量改其他服务的表（通过各服务 RPC 完成重置） |
| Trading | 挂单、下架、购买、交易税、交易流水 | 不实现道具合法性/归属校验之外的库存扣减（见第六章缺口 G1） |
| Steam | 会话校验、成就、排行榜、云存档、VAC/EAC 上报 | 不承载游戏业务规则，不代替 AntiCheat 判定 |
| AntiCheat | 行为采样、异常判定、封禁状态、违规记录 | 不阻断业务写路径（只提供查询与标记，封禁由调用方查询生效） |

### 4.2 关于“战斗模块”

概要设计《完整版》3.9 新增了“战斗模块”，但 8 个服务中没有 BattleService。**技术结论**：

- 战斗**表现层**（动作、命中特效、AI 表现、PCG 塔层装配）由客户端权威渲染，客户端只上报结果；
- 战斗**结算**（是否通关、经验、掉落、成就、反作弊采样）归 TowerClimbService，由其串联 CharacterGrowth / AntiCheat / Steam；
- 因此不存在“第九个服务”。若后续要做服务器权威战斗（帧同步/状态同步），需新增独立立项，不在第一阶段范围。

这条结论用于校正《战斗模块详细设计》中“服务器主导数值计算 / 服务器同步管控 AI”的表述：当前架构下这些能力**没有落地载体**，文档层面保留为目标态，工程层面以客户端表现 + 服务端结算为准。

### 4.3 缺失服务与临时归属（阶段 1 明确的技术债）

| 缺口 | 现象 | 阶段 1 处置 | 目标态 |
| --- | --- | --- | --- |
| 无 Inventory/ItemService | `trade_listings.item_id`、`GetFloorReward.item_ids` 无归属校验来源，`schema.sql` 无道具表 | Trading 只落库不校验归属，字段注释 `TODO(G1)` | 新增道具服务或由 CharacterGrowth 托管背包（需产品决策） |
| 无 Gateway/接入层 | 客户端需知道 8 个端口，鉴权散落在各服务 | 客户端直连 8 端口，仅限本机/内网 | 新增 Gateway（对外 1 个端口 + 统一鉴权） |
| 无社交/组队/聊天服务 | 概要设计《完整版》3.8.1、组队爬塔无后端 | 不实现，接口不预埋 | 独立立项，需先定 TcaplusDB/消息存储替代方案 |
| 无运营后台 | 配置热更、封禁解封无入口 | 直接改 `service_config.json` 并重启 | 运营工具层 B/S（概要设计《完整版》3.8.6） |

### 4.4 ID、时间与文本契约

| 项 | 约定 | 理由 / 现状 |
| --- | --- | --- |
| 玩家标识 | `uint64 steam_id`，全链路唯一，不加 `player_id` 二次概念 | proto 与 schema 已统一为 `steam_id`；《分模块详细设计》中的 `player_id varchar(64)` 与之冲突，**以 `steam_id` 为准** |
| 时间 | 一律 Unix 秒（UTC），落库为 `BIGINT UNSIGNED` | schema 中 `*_time` 均为 BIGINT；文档中的 `datetime` 字段作废 |
| 业务配置 ID | `skill_id`、`resonance_id`、`item_id`、`task_id` 均为 `uint32`，来自配置表而非数据库自增 | 与 proto 一致 |
| 字符串 | 统一 UTF-8；服务日志必须带 `service`、`trace_id`、`steam_id` | 中文日志需 MSVC `/utf-8` |
| 金额/价格 | `uint32` 以“基础货币最小单位”计，禁止浮点 | 避免汇率与精度争议 |

### 4.5 trace_id 与可观测性最小集

阶段 1 每个请求生成 `trace_id`（16 字节十六进制），通过 gRPC metadata key `x-trace-id` 透传，日志格式增加该字段。这是后续排障的最低成本投入，也便于第五阶段接入分布式追踪而不改业务代码。

## 五、配置管理边界

### 5.1 现状问题

- `ConfigManager` 只支持 `GetString(section, key)` 两层取值，而 `service_config.json` 是 `services[]` 数组 + `database.mysql.host` 三层嵌套，**现有 API 读不到任何有效配置**；
- `ServiceClient::Initialize()` 把 8 个地址硬编码在 `.cpp` 中，配置改动不生效；
- 数据库密码明文写在受版本管理的 JSON 中。

### 5.2 目标设计

1. `ConfigManager` 增加点分路径读取：`GetString("database.mysql.host")`、`GetUint32("database.mysql.port")`；保留原两参数重载用于兼容（内部拼成 `section.key`）。
2. 增加服务定位能力：`GetServicePort("TowerClimbService")`、`GetServiceHost(name)`，从 `services[]` 查表，找不到时回落到 `CommonDef::ServicePort` 并打 WARN。
3. 增加环境变量覆盖：`ET_<大写路径下划线>`，如 `ET_DATABASE_MYSQL_HOST`、`ET_DATABASE_MYSQL_PASSWORD`、`ET_SERVICE_TOWERCLIMBSERVICE_PORT`。优先级：环境变量 > 配置文件 > 编译期默认值。
4. 启动参数：`--config <path>`，默认 `../Config/service_config.json`（相对工作目录），容器内为 `/app/Config/service_config.json`。
5. 密钥不入库：生产环境 MySQL/Redis 口令只由环境变量注入，仓库内 JSON 仅保留占位符。

配置项分类（边界）：

| 类别 | 示例 | 变更是否需重启 |
| --- | --- | --- |
| 进程级 | 端口、连接池大小、日志级别、线程数 | 需要 |
| 中间件 | MySQL/Redis 地址、超时 | 需要（阶段 1） |
| 业务参数 | 经验曲线、掉率、交易税率 | 阶段 1 也需要；阶段 3 做热更（`Reload()` 已有骨架） |

### 5.3 服务间调用的超时与重试边界

| 场景 | 超时 | 重试 | 幂等要求 |
| --- | --- | --- | --- |
| 客户端 → 任意服务 | 3s | 不重试（由客户端交互决定） | 写接口需幂等键 |
| 服务 → 服务（读） | 500ms | 1 次，间隔 100ms | 天然幂等 |
| 服务 → 服务（写） | 1s | **不重试**，返回失败由上层补偿 | 必须支持幂等键 |
| Season 重置批量编排 | 单次 5s × N 批 | 允许重试，必须幂等 | 以 `season_id` 为幂等键 |

写操作不自动重试是硬规则：gRPC 默认不保证 exactly-once，重试可能造成重复扣减。

## 六、跨领域待决问题（不在本文裁决）

这些问题需要产品/主程/运维共同决策，本文只登记，避免开发阶段反复返工：

1. **道具与背包归属**：是否新增 Inventory 服务，或由 CharacterGrowth 承载？影响 Trading/TowerClimb 的契约。
2. **服务器权威程度**：战斗是否长期停留在“客户端表现 + 服务端结算”？若是，反作弊只能做事后判定，需产品接受。
3. **TcaplusDB 去留**：本文建议移除（见《数据模型与持久化策略》）；如坚持保留，需明确采购与部署形态。
4. **接入层**：何时引入 Gateway、是否对外暴露 gRPC（HTTP/2 + TLS）还是转为 WebSocket/HTTP。
5. **跨平台**：MacOS/Linux 客户端是否仍在首版范围（当前 uproject 仅 Windows）。
6. **社交/组队/聊天**：概要设计《完整版》已写入功能，但无服务、无存储方案。
7. **赛季重置的批量规模**：全量玩家重置是同步编排还是离线批处理，直接决定 Season 服务是否需要引入任务队列。
8. **Steam 服务部署位置**：Steam 回调/鉴权是否要求公网可达，影响网络分区设计。
