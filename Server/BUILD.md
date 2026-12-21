# Server 构建说明

本文记录服务端 `proto → protoc → CMake → 可执行文件` 构建链的打通方式、可复现命令与验证结果。
本次改动只涉及构建系统、进程入口与编译错误修复，**未修改** `Common/proto/*.proto`、`DataLayer/MySQL/schema.sql` 及任何玩法契约。

## 1. 构建目标与产物

| 目标 | 说明 | 端口 |
| --- | --- | --- |
| `CommonProtos` | 由 8 份 proto 生成的 `*.pb.*` / `*.grpc.pb.*` 静态库 | - |
| `Common` | Logger、ConfigManager、DatabasePool、RedisPool、GrpcClient、ServiceClient、ServiceRunner | - |
| `CharacterGrowthService` | 角色成长服务 | 8001 |
| `SkillSystemService` | 技能体系服务 | 8002 |
| `TowerClimbService` | 爬塔玩法服务 | 8003 |
| `SkillResonanceService` | 技能共鸣服务 | 8004 |
| `SeasonService` | 赛季制服务 | 8005 |
| `TradingService` | 自由交易服务 | 8006 |
| `SteamService` | Steam 平台适配服务 | 8007 |
| `AntiCheatService` | 反作弊服务 | 8008 |

> 仓库中不存在 `Gateway` 服务，也没有对应的 proto（全仓检索 `Gateway`/`网关` 均无结果），8 个服务都是客户端直连的 gRPC 服务。
> 为不新增/改动 proto 契约，本次以 **`Common` + `CharacterGrowthService`（8001）** 作为第一个纵向切片验证构建链，随后覆盖全部 8 个服务。

## 2. 依赖安装（Debian 13 / trixie）

已验证版本：CMake 3.31.6、GCC 14.2.0、protoc 3.21.12、gRPC 1.51.1、spdlog 1.15.2、
nlohmann_json 3.11.3、OpenSSL 3.5.10、MariaDB Connector/C 3.4.10、hiredis 1.2.0、redis-plus-plus 1.3.14。

```bash
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build pkg-config \
    protobuf-compiler libprotobuf-dev \
    libgrpc++-dev protobuf-compiler-grpc \
    libspdlog-dev nlohmann-json3-dev libssl-dev \
    default-libmysqlclient-dev libhiredis-dev
```

两个非 apt 依赖：

1. **redis-plus-plus**：Debian/Ubuntu 未提供 `libredis++-dev`，需从源码安装到 `/usr/local`。

   ```bash
   curl -sL -o redis-plus-plus.tar.gz \
       https://codeload.github.com/sewenew/redis-plus-plus/tar.gz/refs/tags/1.3.14
   tar xzf redis-plus-plus.tar.gz && cd redis-plus-plus-1.3.14
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
       -DREDIS_PLUS_PLUS_BUILD_ASYNC=OFF -DREDIS_PLUS_PLUS_BUILD_TEST=OFF \
       -DREDIS_PLUS_PLUS_CXX_STANDARD=17 -G Ninja
   sudo cmake --build build --target install
   ```

2. **hiredis 包名桥接**：redis-plus-plus 的 CMake 包调用 `find_dependency(hiredis)`，而 Debian 安装的是
   `HiredisConfig.cmake`（大写 H），在大小写敏感的文件系统上会找不到。仓库内的
   `Server/cmake/shims/hiredis/hiredis-config.cmake` 已作为兼容层，由顶层 CMake 自动加入
   `CMAKE_PREFIX_PATH`（仅 UNIX），无需改系统文件。

> 若环境通过 HTTP 代理联网，`sudo` 会丢弃 `http_proxy` 等变量，需使用 `sudo -E apt-get ...`。

## 3. 可复现构建命令

全量构建：

```bash
cmake -S Server -B Server/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build Server/build -j 8
```

只构建 Common 与生成的 proto（不构建 8 个服务）：

```bash
cmake -S Server -B Server/build-common -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DET_BUILD_SERVICES=OFF
cmake --build Server/build-common --target Common -j 8
```

单独构建某个服务：

```bash
cmake --build Server/build --target CharacterGrowthService -j 8
```

生成代码位置：`Server/build/Common/generated/`（每份 proto 产出 `.pb.h/.pb.cc/.grpc.pb.h/.grpc.pb.cc`，共 32 个文件）。
服务可执行文件位置：`Server/build/Services/<模块>/<名称>Service`。

## 4. 验证结果

- `cmake --build` 全量 73 个构建步骤成功，产出 8 个可执行文件，无链接错误。
- 在 `Server/` 目录下同时启动 8 个服务，`ss -ltn` 确认 8001–8008 全部处于 `LISTEN`。
- 向进程发送 `SIGTERM` 后 8 个进程全部正常退出（无残留监听），日志包含启动与关闭记录。
- 日志示例（`Server/logs/CharacterGrowthService.log`）：

  ```
  [2026-12-21 15:02:38.980] [info] [15848] [:] Logger initialized for service: CharacterGrowthService
  [2026-12-21 15:02:38.989] [info] [15848] [:] CharacterGrowthService listening on 127.0.0.1:8001
  [2026-12-21 15:02:41.947] [info] [16157] [:] Received signal 15, shutting down CharacterGrowthService
  ```

启动方式：在 `Server/` 下执行 `./build/Services/Season/SeasonService`，服务会读取
`Config/service_config.json` 中的监听地址与端口；也可用 `ET_CONFIG_PATH` 指定其他配置路径。

## 5. 构建链改动

- 新增 `Server/cmake/ProtoGen.cmake`：`et_add_proto_library()` 调用 `protoc` + `grpc_cpp_plugin`，
  生成物进入构建目录，不污染源码树，并导出 include 路径。
- 新增 `Server/cmake/FindMySQL.cmake`：通过 pkg-config/路径查找 MySQL C API，提供 `MySQL::MySQL`；
  在 Linux 上由 MariaDB Connector/C 提供（代码仅使用 C API）。
- 新增 `Server/cmake/ServiceHelpers.cmake`：`et_add_service()` 统一 8 个服务的编译/链接/安装规则，
  各服务 `CMakeLists.txt` 只保留源文件清单。
- 顶层 `CMakeLists.txt`：改用 gRPC/Protobuf/spdlog/nlohmann_json/redis++ 的 imported target，
  新增 `ET_BUILD_SERVICES` 开关（可先只构建 Common）。
- 新增 `Common/include/ServiceRunner.h`、`Common/src/ServiceRunner.cpp` 与 8 个 `src/main.cpp`：
  服务骨架此前没有入口，无法链接成可执行文件；现在统一负责配置加载、日志初始化、
  gRPC 监听与 SIGINT/SIGTERM 优雅退出（非 Windows 用 `sigwait`，避免在信号处理函数里调用 gRPC 造成死锁）。
- 编译修复（不改变接口语义）：
  - `ErrorCode` 类与 `namespace ErrorCode` 同名冲突，工具类改名为 `ErrorCodeHelper`；错误码常量仍在原命名空间。
  - `GrpcClient` 的 channel 改为 `shared_ptr`（`grpc::CreateCustomChannel` 返回 `shared_ptr`）。
  - `RedisPool` 移除不存在的 `sw::redis::RedisPool`，改用线程安全的 `sw::redis::Redis`，并补充
    `ZAdd/ZRange/ZRank` 供排行榜使用。
  - 服务骨架补齐 `<memory>` 等缺失头文件、缺失的私有方法声明（`GetCurrentTimestamp`、`GetCacheKey`、
    `BuildProficiencyTable` 等），并按 proto package 限定生成类型（如 `::SteamService::ValidateSessionRequest`）。

## 6. 未覆盖项与阻塞点

- **Gateway**：仓库无此服务与 proto，未新增。若架构上确有统一网关，需要先由架构师定义 proto 契约。
- **TcaplusDB 客户端缺失**：Season/Trading/AntiCheat 的配置声明了该依赖，但当前代码未引用 TcaplusDB SDK，
  因此不影响构建；接入时需补客户端库。
- **Steamworks SDK 缺失**：SteamService 目前只定义了 `STEAM_ENABLED`，未包含 SDK 头文件，构建不需要 SDK。
- **MySQL/Redis 实例未部署**：服务可以启动并监听，但未初始化连接池；涉及数据的 RPC 会返回错误。
  上线前需部署 MySQL 8.0/Redis 6.0 并完成连接初始化与缓存一致性策略。
- **Windows/MSVC 未验证**：CMake 仍保留 WIN32 分支（ZLIB、wldap32、crypt32），但本次仅在 Linux/GCC 14 上验证；
  跨平台差异需与架构师对齐后再在 MSVC 2022 上回归。
