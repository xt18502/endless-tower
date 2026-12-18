# 无尽之塔（Endless Tower）游戏项目

## 项目概述

《无尽之塔》是一款基于UE5.3引擎开发的Steam平台动作角色扮演游戏，采用分布式微服务架构，首发平台为 Win64（Windows 10/11 64 位），暂不发行 macOS / Linux（SteamOS）/ Steam Deck 版本。

## 技术栈

- **客户端**：UE5.3、C++、UE UMG、UE PCG、FMOD Studio、Steamworks SDK 1.59+（仅 Win64 目标平台）
- **服务器**：C++20、微服务架构、gRPC + Protobuf（内部通信）、WebSocket 网关（对外接入）、MSVC 2022
- **数据层**：MySQL 8.0、Redis 6.0、TcaplusDB（选配，客户端库暂缺，首发不启用）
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
│   ├── Gateway/            # 统一接入网关（WebSocket + 鉴权，8000）
│   ├── Services/           # 微服务（内部 gRPC）
│   │   ├── CharacterGrowth/   # 角色成长服务（8001）
│   │   ├── SkillSystem/       # 技能体系服务（8002）
│   │   ├── TowerClimb/        # 爬塔与战斗结算服务（8003，注册 CombatService）
│   │   ├── SkillResonance/    # 技能共鸣服务（8004）
│   │   ├── Season/            # 赛季制服务（8005，赛季重置编排者）
│   │   ├── Trading/           # 自由交易服务（8006）
│   │   ├── Steam/             # Steam 平台适配服务（8007，公网可达）
│   │   ├── AntiCheat/         # 反作弊服务（8008）
│   │   └── Item/              # 道具/背包/货币服务 ItemService（8009，唯一账务入口）
│   ├── Common/             # 公共代码与 proto 契约
│   └── Config/             # 服务配置（service_config.json）
├── DataLayer/              # 数据层
│   ├── MySQL/              # MySQL 配置与脚本
│   └── Redis/              # Redis 配置与脚本
├── Deploy/                 # 部署目录（规划中，第一阶段随 M1 补齐 Docs/Scripts）
└── Doc/                    # 设计文档
    ├── 概要设计/            # 概要设计文档
    ├── 详细设计/            # 详细设计文档
    └── 需求说明/            # 需求说明文档
```

## 开发环境配置

### 客户端（仅 Win64）
1. 安装 UE5.3 引擎
2. 安装 FMOD Studio
3. 下载 Steamworks SDK 1.59+ 并放置到 `Client/Plugins/Steamworks SDK` 目录
4. 打开 `Client/EndlessTower.uproject` 文件启动项目（TargetPlatforms 仅 Windows）

### 服务器
1. 安装 Visual Studio 2022（MSVC 2022）与 CMake 3.20+
2. 安装 Protobuf 3.21+、gRPC 1.54+、OpenSSL 3.x（建议用 vcpkg 统一管理）
3. 安装 MySQL 8.0、Redis 6.0
4. 执行 `DataLayer/MySQL/schema.sql` 初始化数据库
5. 配置 `Server/Config/service_config.json`（含网关 8000 与 9 个业务服务 8001–8009）

## 开发流程

1. **客户端开发**：在UE5编辑器中开发游戏逻辑、UI、塔层 PCG 生成、战斗表现等
2. **服务器开发**：使用C++20开发微服务，内部统一 gRPC，对外只经网关
3. **数据层配置**：设置数据库表结构、缓存策略等
4. **Steam适配**：集成Steamworks SDK，实现登录、成就、排行榜等功能
5. **测试与部署**：本地测试、Win64 兼容性测试，最终通过 Steam Pipe 部署

## 注意事项

- 遵循UE5的代码规范和最佳实践
- 服务器采用微服务架构，确保各服务独立可扩展
- 数据存储采用多层结构，确保数据安全和性能
- 严格遵循Steam平台规范，确保顺利通过审核
- 定期进行代码审查和性能优化

## 联系方式

如有问题，请联系项目团队。