# 《无尽之塔》Steam发布版 - 第一阶段骨架打通实施计划

> 文档定位：技术落地系列第 6 篇。把前 5 篇的设计拆成**可逐项勾选、可验证**的施工单。第一阶段的目标只有一个：**让 8 个服务进程真实跑起来，并跑通一条最小业务链路**。不追求玩法完整。

## 一、阶段目标与验收（Definition of Done）

### 1.1 一句话目标

在干净的 Windows 开发机上，按文档执行 4 条命令，得到「8 个可执行文件 + 8 个健康运行的服务进程 + 一条成功的最小业务调用链」。

### 1.2 验收清单（逐项可执行）

| # | 验收项 | 命令/操作 | 通过标准 |
| --- | --- | --- | --- |
| A1 | 依赖安装 | `cmake --preset windows-msvc` | configure 成功，无 `find_package` 报错 |
| A2 | proto 生成 | 查看 `build/gen/*/` | 8 份 proto 各生成 `.pb.h/.pb.cc/.grpc.pb.h/.grpc.pb.cc` |
| A3 | 全量构建 | `cmake --build --preset windows-msvc-debug` | 产出 8 个 exe，0 error |
| A4 | 数据库就绪 | `mysql < DataLayer/MySQL/schema.sql` | 13 张表存在 |
| A5 | 中间件就绪 | `mysqladmin ping` / `redis-cli PING` | 均返回成功 |
| A6 | 8 进程启动 | `Deploy/Scripts/start_all.ps1` | 8 个窗口/服务常驻，日志无 FATAL |
| A7 | 健康检查 | `grpcurl -plaintext 127.0.0.1:800X grpc.health.v1.Health/Check` | 全部 `SERVING` |
| A8 | 契约可见 | `grpcurl -plaintext 127.0.0.1:8003 list` | 列出 5 个方法 |
| A9 | 读写链路 | ① `GetPlayerInfo`（首次调用应自动建档）② `UPDATE player_character SET available_points=5` ③ `AllocateAttribute(strength,2)` ④ 再 `GetPlayerInfo` | 第二次读取 `strength` 增加 2、`available_points` 减少 2，MySQL 中数据一致 |
| A10 | 冒烟脚本 | `python Deploy/Scripts/smoke_test.py` | 退出码 0，输出 5 个步骤全 PASS |

A9 是“骨架真通”的分水岭：它同时验证了 proto 生成、gRPC 调用、配置读取、MySQL 连接、Redis 连接、业务 Manager 落库六个环节。

### 1.3 明确不做（防止范围蔓延）

- 不做客户端联调（客户端当前缺 `Target.cs`、插件缺失，见构建文档 P2-4）；
- 不做战斗权威化、不做 PCG 服务端生成；
- 不做赛季自动重置、不做 Gateway、不做鉴权；
- 不做 TcaplusDB、不做 ClickHouse、不做分布式追踪；
- 不做道具/背包服务（缺口 G1，等产品决策）；
- 不修改 `DataLayer/MySQL/schema.sql` 与 `Server/Common/proto/*.proto` 的**语义**（允许新增 RPC，但不允许改已有字段语义）。

## 二、里程碑与任务

依赖顺序：`M0 → M1 → M2 → M3 → M4 → M5`。M1/M2 部分可并行（不同人改不同文件），M3 依赖 M1/M2 完成。

### M0 工具链与依赖（复杂度 S）

| ID | 任务 | 涉及文件 | 验收 |
| --- | --- | --- | --- |
| M0-1 | 安装 VS2022（C++ 工作负载）、CMake 3.24+、vcpkg | 环境 | `cmake --version`、`vcpkg version` 可用 |
| M0-2 | 新增 `Server/vcpkg.json` 并锁定 `builtin-baseline` | `Server/vcpkg.json` | `vcpkg install` 拉齐 9 个依赖 |
| M0-3 | 新增 `Server/CMakePresets.json` | `Server/CMakePresets.json` | `cmake --preset windows-msvc` 可执行 |
| M0-4 | 安装/启动 MySQL 8.0、Redis 6+（本机或 `Deploy/Compose/docker-compose.infra.yml`） | `Deploy/Compose/` | 3306/6379 可连 |
| M0-5 | 从 `service_config.json` 移除 `tcaplusdb` 配置块与 3 处 `TcaplusDB` 依赖 | `Server/Config/service_config.json` | 文件无 `tcaplus` 字样 |
| M0-6 | `.gitignore` 增加 `build/`、`*.pb.cc`、`*.pb.h`、`logs/` | `.gitignore` | 生成物不被提交 |

> 注意：M0-5 是**配置变更**，需在 PR 描述中说明“TcaplusDB 依赖移除”的原因（引用数据文档 6.2），避免评审误判为遗漏。

### M1 proto 工程化（复杂度 M）

| ID | 任务 | 涉及文件 | 验收 |
| --- | --- | --- | --- |
| M1-1 | 新增 `Server/cmake/ETProto.cmake`（`et_proto_library`） | 新增 | 单测：`add_subdirectory` 后 `TowerClimbProto` 目标存在 |
| M1-2 | 顶层 CMake 引入 `ETProto`/`ETService`，删除 `find_package(MySQL)` 与 `GRPC_LIBRARIES` | `Server/CMakeLists.txt` | A1 通过 |
| M1-3 | 8 个服务 CMake 改为 `et_proto_library + et_add_service` | `Server/Services/*/CMakeLists.txt` | 8 个目标出现在 build 中 |
| M1-4 | 校验生成代码符号：`TowerClimbService::TowerClimbService::Service` | `build/gen/TowerClimbProto/tower_climb.grpc.pb.h` | 命名空间与 5.3 节描述一致 |
| M1-5 | 若 proto 间存在同名 message 冲突，重新检查 8 份 proto 的 message 命名 | `Common/proto/*.proto` | 全量生成无重定义错误 |

**风险**：`protobuf::protoc` 目标在 vcpkg CONFIG 模式下可用；若团队用的是系统安装的 protoc，需把 `COMMAND protobuf::protoc` 换成 `${Protobuf_PROTOC_EXECUTABLE}`。二者选其一，不要混用。

### M2 Common 基础设施修复（复杂度 M）

| ID | 任务 | 涉及文件 | 验收 |
| --- | --- | --- | --- |
| M2-1 | `ErrorCode` 统一为命名空间 + 自由函数（删类） | `Common/include/ErrorCode.h`、`Common/src/ErrorCode.cpp` | 8 个服务中 `ErrorCode::DATABASE_ERROR` 可编译 |
| M2-2 | 新增 `TimeUtil`（`GetCurrentTimestamp()` 返回 Unix 秒） | 新增 `Common/include/TimeUtil.h`、`Common/src/TimeUtil.cpp` | 20 处调用点编译通过 |
| M2-3 | `ConfigManager` 支持点分路径 + `GetServicePort/GetServiceHost` + 环境变量覆盖 | `ConfigManager.h/.cpp` | 单测：读 `database.mysql.host` 正确 |
| M2-4 | `ServiceClient` 从配置读取地址 | `Common/src/ServiceClient.cpp` | 改端口后无需重编 |
| M2-5 | `DatabasePool.h` 头文件改 `<mysql.h>`；`RedisPool.h` 补 `<chrono>` | 两个头文件 | Linux/Windows 均可编译 |
| M2-6 | `Logger::Initialize` 目录不存在时不抛异常（创建目录 + try/catch） | `Common/src/Logger.cpp` | 删除 logs 目录后启动不崩 |
| M2-7 | `Common/CMakeLists.txt` 补 `find_package(OpenSSL)`、改导入目标链接 | `Common/CMakeLists.txt` | A3 通过 |
| M2-8 | 删除未使用的 `PlayerSession` | `Common/include/CommonDef.h` | 无引用编译错误 |
| M2-9 | 实现 `IArchiveWriter` + `JsonlArchiveWriter` | 新增 | 调用一次生成 `archive/trade/2026-..jsonl` |

### M3 8 个服务入口（复杂度 M）

| ID | 任务 | 涉及文件 | 验收 |
| --- | --- | --- | --- |
| M3-1 | 新增 8 个 `main.cpp`（按构建文档 5.2 模板） | `Services/*/src/main.cpp` | 8 个 exe 产出（A3） |
| M3-2 | 修正 8 个 `*ServiceImpl.h/.cpp` 的 proto 命名空间限定 | `Services/*/include/*.h`、`src/*.cpp` | 编译 0 error |
| M3-3 | 修正 `TowerClimbServiceImpl::SaveProgress` 响应类型 | `TowerClimbServiceImpl.cpp` | 编译 0 error |
| M3-4 | 启用 gRPC 健康检查 + 反射 | 8 个 `main.cpp` | A7、A8 通过 |
| M3-5 | 统一日志格式与 `trace_id` 占位 | `Common/src/Logger.cpp` | 日志含 `service`、`trace_id` 字段 |
| M3-6 | 8 个服务各写 1 条启动日志与退出日志 | 8 个 `main.cpp` | 启停日志可追踪 |

可并行：8 个 `main.cpp` 可由不同人按模板复制，但**必须同一模板**，避免 8 份不一致（评审时对比 diff）。

### M4 数据层接通（复杂度 M~L）

| ID | 任务 | 涉及文件 | 验收 |
| --- | --- | --- | --- |
| M4-1 | 导入 `schema.sql`；核对 13 张表 | `Deploy/Scripts/init_db.sh` | A4 通过 |
| M4-2 | 各 Manager 的 SQL 与实际表字段逐条核对（重点：`player_character` 列名、`season_tasks` 唯一键） | 8 个 Manager `.cpp` | 冒烟无 `Unknown column` |
| M4-3 | 写操作改条件更新/事务（属性分配、交易购买、任务领奖） | `AttributeManager`、`TradingManager`、`SeasonManager` | 并发 10 次不超发（脚本验证） |
| M4-4 | `SteamManager::SyncCloudSave` 改参数化/转义 | `SteamManager.cpp` | 含单引号的存档可写入 |
| M4-5 | Redis key 统一为 `et:{env}:...`，补 TTL | 各 Manager | `redis-cli KEYS 'cache:*'` 为空 |
| M4-6 | 修复 `CharacterGrowthHandler` 缓存命中返回空对象 | `CharacterGrowthHandler.cpp` | 二次读取返回真实数据 |
| M4-7 | 增加 `GetOrCreate` 默认建档逻辑 | `CharacterGrowthHandler`、`TowerProgressManager` | 新 `steam_id` 首次调用即成功 |

M4 是缺陷最集中的阶段。建议顺序：先 M4-1/4-2（能跑通读），再 M4-3/4-4（写正确性），最后 M4-5/4-6（缓存）。

### M5 冒烟验证与最小 CI（复杂度 S~M）

| ID | 任务 | 涉及文件 | 验收 |
| --- | --- | --- | --- |
| M5-1 | 编写 `Deploy/Scripts/smoke_test.py`（健康检查 + 9 条 RPC） | 新增 | A10 通过 |
| M5-2 | 编写 `Deploy/Scripts/start_all.ps1` / `stop_all.ps1` | 新增 | A6 通过 |
| M5-3 | 落地 `Deploy/Compose/docker-compose.dev.yml` 与 `docker-compose.infra.yml` | `Deploy/Compose/` | Linux 下 `up` 成功（阶段 2 验证） |
| M5-4 | （可选）串联 `CompleteFloor → CharacterGrowth.LevelUp`，验证跨服务调用 | `TowerClimbServiceImpl.cpp` | 通关后角色等级/经验变化 |
| M5-5 | （可选）一个 ctest 用例：启动 8001 并调用 `GetPlayerInfo` | `Server/tests/` | `ctest` 通过 |
| M5-6 | 记录 proto 的 commit 与可执行文件版本 | `Deploy/Docs/02-部署手册.md` | 版本可追溯 |

M5-4 是“跨服务链路是否通”的唯一证明。**建议做**，但只在 M4 全部通过后做，否则会把业务缺陷误判为 RPC 缺陷。

## 三、任务依赖图

```
M0-1 ─┬─ M0-2 ─┬─ M0-3 ─┐
      ├─ M0-4 ─┤         ├─ M1-2 ─ M1-3 ─┐
      └─ M0-5 ─┘   M1-1 ─┘               │
                                          ├─ M3-1 ─ M3-2 ─ M3-3 ─ M3-4 ─┐
M2-1 ─ M2-2 ─ M2-3 ─ M2-4 ─ M2-5 ─ M2-6 ─ M2-7 ─ M2-8 ─ M2-9 ──────────┤
                                                                         ├─ M4-1 ─ M4-2 ─ M4-3 ─ M4-4 ─ M4-5 ─ M4-6 ─ M4-7 ─ M5
M0-4 ───────────────────────────────────────────────────────────────────┘
```

关键路径：`M0 → M1 → M3-2 → M4-2 → M5`。M2 与 M1/M3 部分并行，但 **M2-1（ErrorCode）与 M2-2（TimeUtil）必须在 M3-2 之前完成**，否则 8 个服务同时报同类编译错误，排查成本翻倍。

## 四、按文件的改动清单（施工索引）

| 文件/目录 | 动作 | 关联任务 |
| --- | --- | --- |
| `Server/vcpkg.json` | 新增 | M0-2 |
| `Server/CMakePresets.json` | 新增 | M0-3 |
| `Server/CMakeLists.txt` | 重写依赖段 + include 自定义模块 | M1-2 |
| `Server/cmake/ETProto.cmake` | 新增 | M1-1 |
| `Server/cmake/ETService.cmake` | 新增 | M1-3 |
| `Server/Common/CMakeLists.txt` | 补依赖、改导入目标 | M2-7 |
| `Server/Common/include/ErrorCode.h`、`src/ErrorCode.cpp` | 重写 | M2-1 |
| `Server/Common/include/TimeUtil.h`、`src/TimeUtil.cpp` | 新增 | M2-2 |
| `Server/Common/include/ConfigManager.h`、`src/ConfigManager.cpp` | 扩展 | M2-3 |
| `Server/Common/src/ServiceClient.cpp` | 改读配置 | M2-4 |
| `Server/Common/include/DatabasePool.h`、`RedisPool.h` | 头文件修正 | M2-5 |
| `Server/Common/src/Logger.cpp` | 健壮性 | M2-6 |
| `Server/Common/include/CommonDef.h` | 删死代码 | M2-8 |
| `Server/Common/include/IArchiveWriter.h`、`src/JsonlArchiveWriter.cpp` | 新增 | M2-9 |
| `Server/Services/*/CMakeLists.txt`（8 个） | 改为函数调用 | M1-3 |
| `Server/Services/*/src/main.cpp`（8 个） | 新增 | M3-1 |
| `Server/Services/*/src/*ServiceImpl.cpp`（8 个） | 命名空间、签名修正 | M3-2、M3-3 |
| `Server/Services/*/src/*Manager.cpp` | SQL/事务/缓存修正 | M4-2 ~ M4-7 |
| `Server/Config/service_config.json` | 移除 TcaplusDB、补 `env`/`pool_size` | M0-5 |
| `Deploy/**` | 新建整套目录 | M5-2、M5-3 |
| `.gitignore` | 增加构建产物 | M0-6 |

## 五、风险与应对

| 风险 | 影响 | 应对 |
| --- | --- | --- |
| protobuf/gRPC 版本不匹配（vcpkg 自动升级） | 生成代码与运行时 ABI 不兼容，出现诡异崩溃 | 锁定 `builtin-baseline`；CI 固定 triplet |
| MySQL 客户端库与 MSVC 运行时不匹配（/MD vs /MT） | 链接冲突、运行时崩溃 | vcpkg 默认动态 CRT；若必须静态，全链路统一 `x64-windows-static` |
| 8 个服务同时改 `Common` 导致编译雪崩 | 阻塞所有人 | M2 由 1 人集中完成并单独合并后再放开 M3 |
| 表字段与文档不一致（旧文档 `player_id`） | 运行时 `Unknown column` | 一切以 `schema.sql` 为准（数据文档 1.1 映射表） |
| 端口被本机其他程序占用 | 启动失败 | 启动脚本预检端口，报错信息给出占用进程 |
| 用客户端上报的经验直接入账（契约缺陷 C1） | 上线后可刷经验 | 阶段 1 明确不做真实发奖串联；M5-4 仅用于验证链路，标记 `TODO(C1)` |
| 交易购买忽略校验（道具服务缺失 G1） | 数据不正确 | Trading 只落流水，禁止对外承诺“交易可用”；发布说明中标注未开放 |

## 六、阶段 1 完成后的状态判定

完成即意味着：

- 仓库从「不可构建」变为「一条命令可构建」；
- 8 个服务从「骨架文件」变为「可启动进程」，具备健康检查与契约反射；
- 数据层真正接通，读写路径可用（以 A9 为准）；
- 部署所需的最小脚本与配置齐备，`Deploy/` 不再是空引用；
- 剩余工作从“能不能跑”转为“业务是否正确”，可以开始按模块详细设计填充逻辑。

**未完成即仍属纸面**：只要 A1~A10 任一项不通过，都不得宣布第一阶段完成，也不得开始赛季/交易/Steam 联调。

## 七、跨领域待决问题（需其他角色输入）

这些问题超出服务端架构职责，本文只登记，不自行裁定：

| # | 问题 | 影响方 | 需要谁决策 |
| --- | --- | --- | --- |
| 1 | 道具/背包/货币体系归属（新增服务 or 挂在 CharacterGrowth） | Trading、TowerClimb、CharacterGrowth | 主程 + 产品 |
| 2 | `available_points` 同时表示属性点与巅峰天赋点，是否需要拆分字段 | CharacterGrowth、Season | 主程 + 原型设计师 |
| 3 | 塔之心核是否作为“道具”而非角色字段 | 角色成长、交易、掉落 | 原型设计师 |
| 4 | 战斗是否长期为“客户端表现 + 服务端结算” | 反作弊、爬塔、客户端 | 主程 + 产品 |
| 5 | 赛季重置采用同步编排还是离线批处理 | Season、运维 | 主程 + 运维 |
| 6 | 是否引入 Gateway 与统一鉴权、何时引入 | 客户端、全部服务 | 架构 + 客户端负责人 |
| 7 | 客户端跨平台（Mac/Linux/SteamOS）是否仍在首版范围 | 客户端、Steam 适配 | 产品 |
| 8 | 社交/组队/聊天是否需要后端服务（当前无服务、无存储） | 概要设计《完整版》3.8.1 | 产品 + 架构 |
| 9 | Steam 服务是否需公网可达（影响网络分区与鉴权方案） | Steam 适配、部署 | 运维 + Steam 适配负责人 |
| 10 | 旧详细设计中的 JSON/TCP 接口描述是否统一废弃（与 gRPC 冲突） | 全部服务、客户端 | 架构（本文已裁决，需文档 owner 确认） |
