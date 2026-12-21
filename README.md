# 无尽之塔（Endless Tower）游戏项目

## 项目概述

《无尽之塔》是一款基于UE5.3+引擎开发的Steam平台动作角色扮演游戏，采用分布式微服务架构，支持跨平台运行。

## 技术栈

- **客户端**：UE5.3+、C++、UE UMG、FMOD、Steamworks SDK 1.59+
- **服务器**：C++、分布式微服务架构、GRPC
- **数据层**：MySQL 8.0+、Redis 6.0+、TcaplusDB
- **部署**：Steam Pipe、阿里云/腾讯云

## 服务边界（V2 开放世界契约）

玩法已确定为“开放大世界 + 32 座塔 + 塔之石 / 天赋 / 掉落 / 合成”。目标态仍为 **8 个进程、8001–8008**，不新增第 9 个进程：

| 端口 | 进程（二进制） | 承载契约 | 说明 |
| --- | --- | --- | --- |
| 8001 | `CharacterGrowthService` | `CharacterGrowthService` | 等级、属性、经验 |
| 8002 | `SkillSystemService` | `SkillSystemService` + `SkillResonanceService` | 共鸣并入技能进程 |
| 8003 | `TowerClimbService` | `TowerClimbService` + `WorldTowerService` | 开放世界 / 32 塔 / 塔实例 / 塔之石 / 天赋 |
| 8004 | `ItemService` | `ItemService` | 道具/背包/装备/钱包/掉落/合成（新增） |
| 8005 | `SeasonService` | `SeasonService` | 赛季、任务、分塔排行榜 |
| 8006 | `TradingService` | `TradingService` | 挂单、交易、税，按物品实例托管 |
| 8007 | `SteamService` | `SteamService` | 登录、成就、云存档 |
| 8008 | `AntiCheatService` | `AntiCheatService` | 行为与资产风控 |

- 运行时配置仍是 [`Server/Config/service_config.json`](Server/Config/service_config.json)，当前 8 个服务条目未改；
- 目标拓扑与 P0–P3 切换顺序见 [`Server/Config/service_topology_v2.json`](Server/Config/service_topology_v2.json)；
- 完整决策、数据所有权、迁移与回滚说明见 [《开放世界服务边界与共享契约（V2）》](Doc/概要设计/《无尽之塔》Steam发布版%20-%20开放世界服务边界与共享契约（V2）.md)。

### 新增契约与迁移

- 契约：`Server/Common/proto/common.proto`、`item.proto`、`world_tower.proto`；
- 既有契约只做增量字段/RPC，`tower_climb.proto` 字段不变并标记 LEGACY；
- 新表：34 张，纯追加，不改既有 13 张表；定义见 `DataLayer/MySQL/schema.sql` 的 V2 追加段；
- 存量库迁移：`DataLayer/MySQL/migrations/002_open_world_contract.sql`；
- 32 塔/天赋/掉落/合成种子：`DataLayer/MySQL/migrations/003_seed_open_world.sql`。

```bash
mysql -u root -p < DataLayer/MySQL/migrations/002_open_world_contract.sql
mysql -u root -p < DataLayer/MySQL/migrations/003_seed_open_world.sql
```

## 目录结构

```
├── Client/                 # 客户端代码
│   ├── Content/            # UE5资源文件
│   │   ├── Characters/     # 角色资源
│   │   ├── Skills/         # 技能资源
│   │   ├── Tower/          # 塔层资源
│   │   ├── UI/             # UI资源
│   │   ├── Audio/          # 音频资源
│   │   └── Steam/          # Steam相关资源
│   ├── Source/             # 客户端源代码
│   │   └── EndlessTower/   # 主模块
│   │       ├── Private/    # 私有代码
│   │       │   ├── Character Growth/  # 角色成长模块
│   │       │   ├── Skill System/      # 技能体系模块
│   │       │   ├── Tower Climb/       # 爬塔玩法模块
│   │       │   ├── Skill Resonance/   # 技能共鸣模块
│   │       │   ├── Season/            # 赛季制模块
│   │       │   ├── Trading/           # 自由交易模块
│   │       │   ├── Steam/             # Steam平台适配模块
│   │       │   ├── UI/                # UI与操作模块
│   │       │   └── Audio/             # 音频与视觉模块
│   │       └── Public/     # 公共代码（与上述模块对应）
│   ├── Plugins/            # 插件
│   │   ├── FMOD/           # FMOD音频引擎
│   │   └── Steamworks SDK/ # Steamworks SDK
│   └── EndlessTower.uproject # UE5项目文件
├── Server/                 # 服务器代码
│   ├── Services/           # 微服务
│   │   ├── CharacterGrowth/   # 8001 角色成长
│   │   ├── SkillSystem/       # 8002 技能体系（V2 同时承载共鸣）
│   │   ├── TowerClimb/        # 8003 爬塔（V2 同时承载 WorldTowerService）
│   │   ├── SkillResonance/    # 8004 共鸣（P2 后并入 8002）
│   │   ├── Season/            # 8005 赛季
│   │   ├── Trading/           # 8006 交易
│   │   ├── Steam/             # 8007 Steam 适配
│   │   ├── AntiCheat/         # 8008 反作弊
│   │   └── Item/              # 8004 道具/掉落/合成（V2 新增，骨架待建）
│   ├── Common/             # 公共代码
│   │   ├── include/        # 公共头文件
│   │   ├── src/            # 公共实现
│   │   └── proto/          # 8 份既有契约 + common/item/world_tower
│   └── Config/             # service_config.json（现行）+ service_topology_v2.json（计划）
├── DataLayer/              # 数据层
│   ├── MySQL/
│   │   ├── schema.sql      # 基线 + V2 追加段
│   │   └── migrations/     # 002 契约迁移、003 种子
│   └── Redis/redis.conf    # Redis 配置
├── Deploy/                 # 规划中，尚未落地
└── Doc/                    # 设计文档
    ├── 概要设计/            # 含《开放世界服务边界与共享契约（V2）》
    ├── 详细设计/            # 详细设计文档
    └── 需求说明/            # 需求说明文档
```

## 开发环境配置

### 客户端
1. 安装UE5.3+引擎
2. 安装FMOD Studio
3. 下载Steamworks SDK 1.59+并放置到 `Client/Plugins/Steamworks SDK` 目录
4. 打开 `Client/EndlessTower.uproject` 文件启动项目

### 服务器
1. 安装C++编译器（MSVC 2022+）
2. 安装CMake 3.20+
3. 安装MySQL 8.0+、Redis 6.0+
4. 配置 `Server/Config/service_config.json` 文件

## 开发流程

1. **客户端开发**：在UE5编辑器中开发游戏逻辑、UI、资源等
2. **服务器开发**：使用C++开发微服务，实现业务逻辑
3. **数据层配置**：设置数据库表结构、缓存策略等
4. **Steam适配**：集成Steamworks SDK，实现登录、成就、排行榜等功能
5. **测试与部署**：进行本地测试、跨平台测试，最终通过Steam Pipe部署

## 注意事项

- 遵循UE5的代码规范和最佳实践
- 服务器采用微服务架构，确保各服务独立可扩展
- 数据存储采用多层结构，确保数据安全和性能
- 严格遵循Steam平台规范，确保顺利通过审核
- 定期进行代码审查和性能优化

## 联系方式

如有问题，请联系项目团队。