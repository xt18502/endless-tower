# 无尽之塔（Endless Tower）游戏项目

## 项目概述

《无尽之塔》是一款基于UE5.3+引擎开发的Steam平台动作角色扮演游戏，采用分布式微服务架构，当前客户端目标平台为 Windows（Win64）。

## 技术栈

- **客户端**：UE5.3+、C++、UE UMG、FMOD、Steamworks SDK 1.59+
- **服务器**：C++、分布式微服务架构、GRPC
- **数据层**：MySQL 8.0+、Redis 6.0+（原规划的 TcaplusDB 无客户端与表定义，已裁定不引入，见 `Doc/技术设计/` 数据模型与持久化策略文档）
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
│   ├── Services/           # 微服务
│   │   ├── Character Growth/  # 角色成长服务
│   │   ├── Skill System/      # 技能体系服务
│   │   ├── Tower Climb/       # 爬塔玩法服务
│   │   ├── Skill Resonance/   # 技能共鸣服务
│   │   ├── Season/            # 赛季制服务
│   │   ├── Trading/           # 自由交易服务
│   │   ├── Steam/             # Steam平台适配服务
│   │   └── AntiCheat/         # 反作弊服务
│   ├── Common/             # 公共代码
│   └── Config/             # 配置文件
├── DataLayer/              # 数据层
│   ├── MySQL/              # MySQL配置与脚本
│   ├── Redis/              # Redis配置与脚本
│   └── TcaplusDB/          # 原规划目录，当前不存在；已裁定不引入 TcaplusDB（见技术设计-数据模型文档）
├── Deploy/                 # 部署编排（规划中，当前仓库尚未提交，结构与文件清单见「技术设计-部署方案」）
│   ├── Docs/               # 部署文档
│   ├── Compose/            # docker-compose 编排
│   ├── Docker/             # 服务端镜像构建
│   ├── Config/             # 分环境配置模板
│   ├── Scripts/            # 初始化、启停、冒烟、备份脚本
│   ├── Systemd/            # Linux 进程托管
│   └── Windows/            # Windows 服务注册
└── Doc/                    # 设计文档
    ├── 概要设计/            # 概要设计文档
    ├── 技术设计/            # 技术落地文档（架构边界、契约、数据、构建、部署、实施计划）
    ├── 详细设计/            # 详细设计文档
    └── 需求说明/            # 需求说明文档
```

> 目录说明：`Deploy/` 目前仅存在于本文档的结构描述中，尚未落地；服务端也还没有可构建的进程入口。把骨架打通到可运行所需的依赖、CMake 改造、入口文件与验收标准，见 `Doc/技术设计/《无尽之塔》Steam发布版 - 构建与依赖清单设计文档.md` 与 `Doc/技术设计/《无尽之塔》Steam发布版 - 第一阶段骨架打通实施计划.md`。

## 开发环境配置

### 客户端
1. 安装UE5.3+引擎
2. 安装FMOD Studio
3. 下载Steamworks SDK 1.59+并放置到 `Client/Plugins/Steamworks SDK` 目录
4. 打开 `Client/EndlessTower.uproject` 文件启动项目

### 服务器
1. 安装C++编译器（MSVC 2022+，C++20）
2. 安装CMake 3.24+（proto 生成依赖新版模块）
3. 安装 vcpkg 并设置 `VCPKG_ROOT`（依赖由 `Server/vcpkg.json` 锁定，含 Protobuf、gRPC、OpenSSL、MySQL 客户端、redis++、spdlog、nlohmann-json）
4. 安装MySQL 8.0+、Redis 6.0+，并导入 `DataLayer/MySQL/schema.sql`
5. 配置 `Server/Config/service_config.json` 文件（敏感项用环境变量覆盖）
6. 构建：`cmake --preset windows-msvc && cmake --build --preset windows-msvc-debug`

> 说明：第 3~6 步是「骨架打通」阶段的目标状态，当前仓库尚未提供 `vcpkg.json`、`CMakePresets.json`、proto 生成规则与各服务 `main.cpp`，因此暂不可构建。完整清单与施工顺序见 `Doc/技术设计/` 下的《构建与依赖清单设计文档》和《第一阶段骨架打通实施计划》。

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