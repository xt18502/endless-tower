# 无尽之塔（Endless Tower）游戏项目

## 项目概述

《无尽之塔》是一款基于UE5.3+引擎开发的Steam平台动作角色扮演游戏，采用分布式微服务架构，支持跨平台运行。

## 技术栈

- **客户端**：UE5.3+、C++、UE UMG、FMOD、Steamworks SDK 1.59+
- **服务器**：C++、分布式微服务架构、GRPC
- **数据层**：MySQL 8.0+、Redis 6.0+、TcaplusDB
- **部署**：Steam Pipe、阿里云/腾讯云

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
│   ├── Services/           # 微服务（8 个独立进程，端口 8001-8008）
│   │   ├── CharacterGrowth/   # 8001 角色成长服务
│   │   ├── SkillSystem/       # 8002 技能体系服务（V2 起同时提供技能共鸣）
│   │   ├── TowerClimb/        # 8003 爬塔玩法服务
│   │   ├── Item/              # 8004 道具/背包服务（V2 新增）
│   │   ├── Season/            # 8005 赛季制服务
│   │   ├── Cosmetic/          # 8006 Steam 外观库存与市场服务
│   │   ├── Steam/             # 8007 Steam平台适配服务
│   │   └── AntiCheat/         # 8008 反作弊服务
│   ├── Common/             # 公共代码（日志/配置/数据层/启动骨架）与 proto 契约
│   ├── Config/             # 配置文件
│   └── Scripts/            # 启停脚本 start_all.sh / stop_all.sh
├── DataLayer/              # 数据层
│   ├── MySQL/              # MySQL配置与脚本
│   ├── Redis/              # Redis配置与脚本
│   └── TcaplusDB/          # TcaplusDB配置与脚本
├── Deploy/                 # 部署相关
│   ├── Docs/               # 部署文档
│   └── Scripts/            # 部署脚本
└── Doc/                    # 设计文档
    ├── 概要设计/            # 概要设计文档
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
1. 安装C++编译器（MSVC 2022+ / GCC 13+）、CMake 3.20+
2. 安装 gRPC、Protobuf、spdlog、nlohmann_json、MySQL 客户端、redis++（含 hiredis）
3. 安装MySQL 8.0+、Redis 6.0+
4. 配置 `Server/Config/service_config.json` 文件；密码等敏感项通过环境变量注入：
   `ENDLESS_TOWER_MYSQL_PASSWORD`、`ENDLESS_TOWER_REDIS_PASSWORD`、`ENDLESS_TOWER_TCPLUS_*`、
   `ENDLESS_TOWER_INTERNAL_TOKEN`（8004 写接口的内部调用令牌）

Linux 构建与启动：

```bash
# 1. 构建：protoc 按 Common/proto/*.proto 生成 gRPC 代码，8 个服务各产出独立可执行文件
cmake -S Server -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"

# 2. 运行 ItemService 契约/幂等/并发/故障注入测试（BUILD_TESTS=ON）
cmake -S Server -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON
cmake --build build -j"$(nproc)"
cd build && ctest --output-on-failure

# 3. 启动 8 个进程（8001-8008），PID 写入 Server/run，日志写入 Server/logs
BUILD_DIR="$PWD/build" Server/Scripts/start_all.sh

# 4. 停止（SIGTERM 优雅退出，超时 10 秒后 SIGKILL）
Server/Scripts/stop_all.sh
```

| 端口 | 进程 | 提供的 gRPC 服务 |
| --- | --- | --- |
| 8001 | CharacterGrowthService | CharacterGrowthService |
| 8002 | SkillSystemService | SkillSystemService、SkillResonanceService（V2 合并） |
| 8003 | TowerClimbService | TowerClimbService |
| 8004 | ItemService | ItemService（V2 由 SkillResonanceService 改为道具服务） |
| 8005 | SeasonService | SeasonService |
| 8006 | CosmeticService | CosmeticService |
| 8007 | SteamService | SteamService |
| 8008 | AntiCheatService | AntiCheatService |

配置文件路径可用 `ENDLESS_TOWER_CONFIG` 覆盖；MySQL/Redis 未就绪时服务仍会启动并打印告警。

### ItemService（8004）契约要点

- **冻结契约**：`Server/Common/proto/item.proto`，P0 共 11 个 RPC——`GetInventory`、`GetItemInfo`、
  `GetItemInstance`、`GetLoadout`、`EquipItem`、`UnequipItem`、`GetLootSnapshot`、`CommitRunDrops`、
  `RollbackRunDrops`、`GrantByMail`、`GetItemLedger`；运维接口 `AdminGrantItem`/`AdminRemoveItem`，
  道具使用 `UseItem` 为 P1 后置（返回 UNIMPLEMENTED）。
- **写接口调用方限制**：写接口必须携带 `x-endless-caller`（内部服务名）与 `x-endless-token`
  （`ENDLESS_TOWER_INTERNAL_TOKEN`），客户端直连返回 `CALLER_NOT_ALLOWED`。
- **掉落结算硬门槛**：`snapshot_sha` 必须与服务端按 `(steam_id, run_id, 排序后的 drops)` 重算一致；
  同一 `drop_uid` 只入库一次；`idempotency_key` 重放返回首次结果（`replayed=true`）。
- **持久化**：`IItemRepository` 抽象，MySQL 可用时用 MySQL 实现，否则降级内存实现（不持久）。
  MySQL 表由独立迁移 `DataLayer/MySQL/migrations/001_item_service_v2.sql` 创建，**不改动 `schema.sql`**。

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