# 《无尽之塔》Steam发布版 - 构建与依赖清单设计文档

> 文档定位：技术落地系列第 4 篇。目标是让 `Server/` 从「可读」变成「一条命令可构建、8 个进程可启动」。本文给出依赖清单、CMake 改造方案、8 个入口点设计，以及当前代码里**必然导致编译/启动失败**的缺陷清单（作为校正代码的依据）。

## 一、平台结论

| 目标 | 结论 | 依据 |
| --- | --- | --- |
| 服务端验证平台 | **Windows 10/11 x64 + MSVC 2022（v143）+ CMake 3.24+** | README 与现有 CMake 均按 MSVC 编写（`_CRT_SECURE_NO_WARNINGS`、`wldap32`、`crypt32`） |
| 服务端 Linux | 阶段 2 支持（Docker 镜像），代码层禁止使用 Windows-only API | 生产环境需要容器化与弹性扩容；SteamOS 是客户端平台，服务端不必跑在 SteamOS |
| 客户端 | **仅 Win64**（`EndlessTower.uproject` 的 `TargetPlatforms: ["Windows"]`） | 与概要设计中“同时适配 Mac/Linux”冲突，技术侧按 Win64 收敛 |
| 编译器标准 | C++20（`set(CMAKE_CXX_STANDARD 20)` 已存在） | gRPC/protobuf 与 redis++ 均满足 |

跨平台硬约束（评审时检查）：

- 使用 `std::filesystem::path` 拼路径，禁止 `"\\"` 硬编码；
- 不使用 `#pragma comment(lib, ...)`、`__declspec`、`winsock2.h`；
- 条件编译只允许出现在 `Server/Common/src/`（连接池、日志），业务代码必须平台无关；
- 所有源文件使用 UTF-8（无 BOM），MSVC 必须加 `/utf-8`，否则中文注释/日志会乱码或报 C2001。

## 二、依赖清单

### 2.1 第三方库

| 库 | 版本 | 用途 | 使用位置 | 获取方式 |
| --- | --- | --- | --- | --- |
| CMake | ≥ 3.24 | 构建 | 全部 | 官方安装包 |
| MSVC | 2022 17.8+（v143） | 编译 | 全部 | VS Installer（含“使用 C++ 的桌面开发”） |
| Protobuf | 3.21.12（libprotobuf + protoc） | 序列化、代码生成 | `Common/proto` | vcpkg `protobuf` |
| gRPC | 1.54.3 | RPC 框架（含 `grpc_cpp_plugin`） | 全部服务 | vcpkg `grpc` |
| OpenSSL | 3.1.x | gRPC TLS、云存档 AES-GCM | Common | vcpkg `openssl` |
| zlib | 1.3 | gRPC 在 Windows 的传递依赖 | Common | vcpkg `zlib` |
| MySQL Client（libmysql / Connector C） | 8.0.x | `DatabasePool` | Common | vcpkg `libmysql` 或本机 MySQL 安装目录 |
| hiredis | 1.1.0 | redis++ 底层 | Common | vcpkg `hiredis` |
| redis-plus-plus | 1.3.10 | `RedisPool` | Common | vcpkg `redis-plus-plus` |
| spdlog | 1.12.0 | `Logger` | Common | vcpkg `spdlog` |
| nlohmann-json | 3.11.3 | 配置解析、缓存序列化 | Common | vcpkg `nlohmann-json` |
| gRPC Health Check | 随 gRPC | 健康检查（C10） | 全部服务 | gRPC 自带 |

版本策略：protobuf 与 gRPC 必须是兼容组合（本文锁定 3.21.12 + 1.54.3）。升级时先跑通冒烟脚本再合并，不做“顺手升级”。

### 2.2 运行期依赖（中间件）

| 组件 | 版本 | 说明 |
| --- | --- | --- |
| MySQL | 8.0.x | 库名 `endless_tower`，字符集 `utf8mb4` |
| Redis | 6.0+（开发可用 7.x） | 缓存/锁/榜单；阶段 1 单实例 |
| TcaplusDB | **不部署** | 见《数据模型与持久化策略》第六章 |

### 2.3 依赖安装

Windows（推荐 vcpkg manifest 模式，版本随仓库锁定）：

```powershell
git clone https://github.com/microsoft/vcpkg C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
$env:VCPKG_ROOT = "C:\vcpkg"
# 依赖由 vcpkg.json 声明，configure 时自动安装
```

Linux（阶段 2，Docker 内构建）：

```bash
apt-get install -y build-essential cmake ninja-build pkg-config \
  libprotobuf-dev protobuf-compiler libgrpc++-dev protobuf-compiler-grpc \
  libssl-dev zlib1g-dev libmysqlclient-dev libhiredis-dev \
  libspdlog-dev nlohmann-json3-dev
# redis-plus-plus 需源码编译或使用 vcpkg
```

## 三、vcpkg.json（新增，仓库根或 `Server/` 下）

```json
{
  "$schema": "https://raw.githubusercontent.com/microsoft/vcpkg-tool/main/docs/vcpkg.schema.json",
  "name": "endless-tower-server",
  "version": "1.0.0",
  "dependencies": [
    "protobuf",
    "grpc",
    "openssl",
    "zlib",
    "libmysql",
    "hiredis",
    "redis-plus-plus",
    "spdlog",
    "nlohmann-json"
  ],
  "builtin-baseline": "<填写团队锁定的 vcpkg commit>"
}
```

`builtin-baseline` 必须填写固定 commit，禁止留空（否则每次构建拉最新版，protobuf/gRPC 组合会漂移）。

## 四、CMake 改造方案

### 4.1 顶层 `Server/CMakeLists.txt`

替换现有 11~25 行的依赖声明段（其中第 14 行 `find_package(MySQL REQUIRED)` 必然失败）与未使用的 `GRPC_LIBRARIES` 变量：

```cmake
cmake_minimum_required(VERSION 3.24)
project(EndlessTowerServer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

find_package(Protobuf CONFIG REQUIRED)
find_package(gRPC CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(Redis++ CONFIG REQUIRED)

# MySQL 客户端：vcpkg 的 libmysql 目标名不稳定，用探测方式，避免绑定具体 port 名
find_path(ET_MYSQL_INCLUDE_DIR NAMES mysql.h)
find_library(ET_MYSQL_CLIENT_LIB NAMES mysqlclient libmysql)
if(NOT ET_MYSQL_INCLUDE_DIR OR NOT ET_MYSQL_CLIENT_LIB)
    message(FATAL_ERROR "找不到 MySQL 客户端库（mysql.h / mysqlclient）。请安装 MySQL Connector/C 或 vcpkg libmysql。")
endif()
add_library(et::mysql UNKNOWN IMPORTED)
set_target_properties(et::mysql PROPERTIES
    IMPORTED_LOCATION "${ET_MYSQL_CLIENT_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "${ET_MYSQL_INCLUDE_DIR}")

include(ETProto)
include(ETService)

add_subdirectory(Common)
add_subdirectory(Services/CharacterGrowth)
add_subdirectory(Services/SkillSystem)
add_subdirectory(Services/TowerClimb)
add_subdirectory(Services/SkillResonance)
add_subdirectory(Services/Season)
add_subdirectory(Services/Trading)
add_subdirectory(Services/Steam)
add_subdirectory(Services/AntiCheat)
```

说明：
- `find_package(MySQL REQUIRED)` 删除；`GRPC_LIBRARIES` 变量删除（gRPC 的 CONFIG 包已提供 `gRPC::grpc++` 目标，不再用裸库名）。
- `add_subdirectory(Common)` 必须在 `find_package` 之后（现有顺序正确，保留）。

### 4.2 `Server/cmake/ETProto.cmake`（新增，protoc 生成）

```cmake
# 用法：et_proto_library(TowerClimbProto PROTOS tower_climb.proto)
function(et_proto_library target)
    cmake_parse_arguments(ARG "" "" "PROTOS" ${ARGN})
    set(_proto_dir "${CMAKE_SOURCE_DIR}/Common/proto")
    set(_gen_dir   "${CMAKE_BINARY_DIR}/gen/${target}")
    file(MAKE_DIRECTORY "${_gen_dir}")

    set(_srcs)
    foreach(_p IN LISTS ARG_PROTOS)
        get_filename_component(_base "${_p}" NAME_WE)
        set(_pb     "${_gen_dir}/${_base}.pb.cc")
        set(_grpc   "${_gen_dir}/${_base}.grpc.pb.cc")
        set(_pb_h   "${_gen_dir}/${_base}.pb.h")
        set(_grpc_h "${_gen_dir}/${_base}.grpc.pb.h")
        add_custom_command(
            OUTPUT "${_pb}" "${_grpc}" "${_pb_h}" "${_grpc_h}"
            COMMAND protobuf::protoc
            ARGS --proto_path="${_proto_dir}"
                 --cpp_out="${_gen_dir}"
                 --grpc_out="${_gen_dir}"
                 --plugin=protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>
                 "${_proto_dir}/${_p}"
            DEPENDS "${_proto_dir}/${_p}" protobuf::protoc gRPC::grpc_cpp_plugin
            COMMENT "protoc ${_p}"
            VERBATIM)
        list(APPEND _srcs "${_pb}" "${_grpc}")
    endforeach()

    add_library(${target} STATIC ${_srcs})
    target_include_directories(${target} PUBLIC "${_gen_dir}" "${_proto_dir}")
    target_link_libraries(${target} PUBLIC gRPC::grpc++ protobuf::libprotobuf)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /W1)   # 生成代码不开高告警
    endif()
endfunction()
```

要点：
1. 生成目录在构建树 `build/gen/<Target>/`，**不入库**（`.gitignore` 增加 `build/`、`*.pb.cc`、`*.pb.h`）。
2. 每个 proto 单独一个静态库，服务只链接自己需要的，物理上落实《服务架构与模块边界》的依赖矩阵。
3. 不能用 `protobuf_generate_cpp`（它不生成 gRPC 存根），必须显式调 `protoc --grpc_out` + `grpc_cpp_plugin`。

### 4.3 `Server/cmake/ETService.cmake`（新增，统一服务目标）

```cmake
# 用法：et_add_service(TowerClimbService
#          SOURCES src/main.cpp src/TowerClimbServiceImpl.cpp ...
#          PROTO_LIBS TowerClimbProto)
function(et_add_service name)
    cmake_parse_arguments(ARG "" "" "SOURCES;PROTO_LIBS" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_include_directories(${name} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_SOURCE_DIR}/Common/include")
    target_link_libraries(${name} PRIVATE Common ${ARG_PROTO_LIBS}
        gRPC::grpc++ gRPC::grpc++_reflection)   # 反射插件需要 grpc++_reflection
    target_compile_features(${name} PRIVATE cxx_std_20)
    target_compile_definitions(${name} PRIVATE _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN)
    if(MSVC)
        target_compile_options(${name} PRIVATE /utf-8 /W4 /permissive-)
    else()
        target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
    install(TARGETS ${name} RUNTIME DESTINATION bin)
endfunction()
```

各服务 `CMakeLists.txt` 从 40 行模板收敛成 6~10 行，例如 `Services/TowerClimb/CMakeLists.txt`：

```cmake
et_proto_library(TowerClimbProto PROTOS tower_climb.proto)
et_add_service(TowerClimbService
    SOURCES
        src/main.cpp
        src/TowerClimbServiceImpl.cpp
        src/TowerGenerator.cpp
        src/TowerProgressManager.cpp
    PROTO_LIBS TowerClimbProto)
```

### 4.4 `Server/Common/CMakeLists.txt` 修正

- 增加 `find_package(OpenSSL REQUIRED)`（当前依赖父目录作用域，单独构建 Common 会失败）；
- 链接改为导入目标：`gRPC::grpc++`、`protobuf::libprotobuf`、`OpenSSL::SSL`、`OpenSSL::Crypto`、`spdlog::spdlog`、`nlohmann_json::nlohmann_json`、`Redis++::redis++`、`hiredis::hiredis`、`et::mysql`；
- `target_compile_definitions` 不再对 Linux 生效（`WIN32_LEAN_AND_MEAN` 只在 `if(WIN32)` 内添加）；
- `target_include_directories(Common PUBLIC ...)` 保留，但**去掉** `proto` 目录的 PUBLIC 暴露（业务代码应通过 `et_proto_library` 目标获取生成头，而不是直接 include `Common/proto` 下的 `.proto`）。

### 4.5 `CMakePresets.json`（新增）

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "windows-msvc",
      "generator": "Visual Studio 17 2022",
      "binaryDir": "${sourceDir}/build/windows-msvc",
      "cacheVariables": {
        "CMAKE_TOOLCHAIN_FILE": "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake",
        "VCPKG_TARGET_TRIPLET": "x64-windows"
      }
    },
    {
      "name": "linux-ninja",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/linux-ninja",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Debug" }
    }
  ],
  "buildPresets": [
    { "name": "windows-msvc-debug", "configurePreset": "windows-msvc", "configuration": "Debug" },
    { "name": "windows-msvc-release", "configurePreset": "windows-msvc", "configuration": "Release" },
    { "name": "linux-ninja", "configurePreset": "linux-ninja" }
  ]
}
```

构建命令：

```powershell
cmake --preset windows-msvc
cmake --build --preset windows-msvc-debug
```

```bash
cmake --preset linux-ninja && cmake --build --preset linux-ninja
```

## 五、8 个服务入口设计

### 5.1 入口清单

| 服务 | 入口文件（新增） | 生成库目标 | 链接的 proto 库 |
| --- | --- | --- | --- |
| CharacterGrowthService | `Services/CharacterGrowth/src/main.cpp` | `CharacterGrowthProto` | character_growth.proto |
| SkillSystemService | `Services/SkillSystem/src/main.cpp` | `SkillSystemProto` | skill_system.proto |
| TowerClimbService | `Services/TowerClimb/src/main.cpp` | `TowerClimbProto` | tower_climb.proto |
| SkillResonanceService | `Services/SkillResonance/src/main.cpp` | `SkillResonanceProto` | skill_resonance.proto |
| SeasonService | `Services/Season/src/main.cpp` | `SeasonProto` | season.proto |
| TradingService | `Services/Trading/src/main.cpp` | `TradingProto` | trading.proto |
| SteamService | `Services/Steam/src/main.cpp` | `SteamProto` | steam.proto |
| AntiCheatService | `Services/AntiCheat/src/main.cpp` | `AntiCheatProto` | anti_cheat.proto |

### 5.2 统一入口模板（以 TowerClimb 为例，其余 7 个只换类名与端口）

```cpp
// Server/Services/TowerClimb/src/main.cpp
#include <grpcpp/grpcpp.h>
#include <grpcpp/health_check_service_interface.h>
#include <grpcpp/ext/proto_server_reflection_plugin.h>

#include <csignal>
#include <filesystem>
#include <memory>
#include <string>

#include "ConfigManager.h"
#include "Logger.h"
#include "DatabasePool.h"
#include "RedisPool.h"
#include "ServiceClient.h"
#include "TowerClimbServiceImpl.h"

namespace
{
    std::unique_ptr<grpc::Server> g_server;

    void HandleSignal(int)
    {
        if (g_server)
        {
            g_server->Shutdown();   // 优雅停机：拒绝新请求，等待进行中的 RPC
        }
    }
}

int main(int argc, char** argv)
{
    const std::string config_path = (argc > 1) ? argv[1] : "Config/service_config.json";

    // 1. 日志（先于一切，保证后续失败有迹可循）
    const std::string log_dir = "logs";
    std::filesystem::create_directories(log_dir);          // 目录不存在会导致 spdlog 抛异常
    Logger::Instance().Initialize("TowerClimbService", log_dir);

    // 2. 配置
    if (!ConfigManager::Instance().Initialize(config_path))
    {
        return 2;
    }

    // 3. 中间件（fail-fast）
    const auto& cfg = ConfigManager::Instance();
    if (!DatabasePool::Instance().Initialize(
            cfg.GetString("database.mysql.host", "127.0.0.1"),
            static_cast<uint16_t>(cfg.GetUint32("database.mysql.port", 3306)),
            cfg.GetString("database.mysql.username", "root"),
            cfg.GetString("database.mysql.password", ""),
            cfg.GetString("database.mysql.database", "endless_tower"),
            cfg.GetUint32("database.mysql.pool_size", 8)))
    {
        LOG_ERROR("MySQL init failed");
        return 4;
    }
    if (!RedisPool::Instance().Initialize(
            cfg.GetString("database.redis.host", "127.0.0.1"),
            static_cast<uint16_t>(cfg.GetUint32("database.redis.port", 6379)),
            cfg.GetString("database.redis.password", ""),
            static_cast<int>(cfg.GetUint32("database.redis.db", 0)),
            cfg.GetUint32("database.redis.pool_size", 4)))
    {
        LOG_ERROR("Redis init failed");
        return 5;
    }
    ServiceClient::Instance().Initialize();

    // 4. gRPC
    const std::string addr =
        cfg.GetServiceHost("TowerClimbService") + ":" +
        std::to_string(cfg.GetServicePort("TowerClimbService"));

    TowerClimbServiceImpl service;
    grpc::EnableDefaultHealthCheckService(true);
    grpc::reflection::InitProtoReflectionServerBuilderPlugin();

    grpc::ServerBuilder builder;
    builder.AddListeningPort(addr, grpc::InsecureServerCredentials());
    builder.RegisterService(&service);
    builder.SetMaxReceiveMessageSize(4 * 1024 * 1024);

    g_server = builder.BuildAndStart();
    if (!g_server)
    {
        LOG_ERROR("Failed to listen on {}", addr);
        return 6;
    }

    std::signal(SIGINT, HandleSignal);
    std::signal(SIGTERM, HandleSignal);

    LOG_INFO("TowerClimbService listening on {}", addr);
    g_server->Wait();

    ServiceClient::Instance().Shutdown();
    RedisPool::Instance().Shutdown();
    DatabasePool::Instance().Shutdown();
    Logger::Instance().Shutdown();
    return 0;
}
```

设计要点：

1. **配置驱动端口**：不得再出现 `ServicePort::TOWER_CLIMB` 硬编码监听（该常量只作 `GetServicePort` 的兜底）。
2. **健康检查 + 反射**：`grpc_health_probe` / `grpcurl list` 可直接验证进程存活与契约是否加载，这两个能力是部署与验收的基础（对应契约缺口 C10）。
3. **优雅停机**：收到 SIGINT/SIGTERM 后 `Shutdown()` 再释放连接池；Windows 下 `std::signal` 对 SIGTERM 无效，需额外处理控制台事件（阶段 2 用服务包装器解决，见部署文档）。
4. 8 个 main 的差异只有 3 处：`Logger::Initialize` 的服务名、`GetServicePort` 的服务名、`RegisterService` 的实例。建议抽 `Common/include/ServiceRunner.h` 模板函数，把重复代码压到 20 行以内（阶段 1 可直接复制，M4 再抽）。

### 5.3 实现类与 proto 命名空间对齐

proto 的 `package` 是 `TowerClimbService`，生成代码位于 `namespace TowerClimbService`，服务基类为 `TowerClimbService::Service`，消息为 `TowerClimbService::GetTowerProgressRequest`。

现有实现（8 个 `*ServiceImpl.h/.cpp`）写的是全局命名空间下的 `::TowerClimbService::Service` 与 `::GetTowerProgressRequest`，其中：

- `::TowerClimbService::Service` 恰好能解析（`package` 生成了同名命名空间），**但消息类型不行**，`::GetTowerProgressRequest` 在全局作用域不存在 → 编译失败。

修正方式（二选一，推荐后者）：

```cpp
// 方案 A：实现文件顶部加
using namespace TowerClimbService;

// 方案 B：全限定（更明确，评审友好）
grpc::Status TowerClimbServiceImpl::GetTowerProgress(
    grpc::ServerContext* context,
    const TowerClimbService::GetTowerProgressRequest* request,
    TowerClimbService::GetTowerProgressResponse* response)
```

头文件中的 `class TowerClimbServiceImpl final : public ::TowerClimbService::Service` 可保留（该写法正确）。

## 六、代码缺陷清单（校正依据）

按“阻塞级别”排序。P0 = 不修必然构建/启动失败；P1 = 能编译但行为错误；P2 = 工程质量问题。

| ID | 位置 | 现象 | 修复 |
| --- | --- | --- | --- |
| P0-1 | `Server/Services/*/src/`（8 个目录） | 无 `main` 函数，`add_executable` 只有业务 `.cpp`，链接期报 `main` 未定义 | 按 5.2 新增 8 个 `main.cpp` |
| P0-2 | `Server/CMakeLists.txt:14` | `find_package(MySQL REQUIRED)`：CMake 无内置 `FindMySQL`，configure 直接失败 | 删除，改用 `find_path/find_library` + `et::mysql` 导入目标 |
| P0-3 | `Server/CMakeLists.txt`（全文） | 没有任何 `protoc` 调用，`*.pb.cc/.pb.h` 不存在，所有 `*ServiceImpl.h` 的 include 失败 | 新增 `cmake/ETProto.cmake` 与 `et_proto_library()` |
| P0-4 | `Server/CMakeLists.txt:21-25` | 定义 `GRPC_LIBRARIES` 但从未使用；又用裸库名 `grpc++` 链接 | 统一改为 `gRPC::grpc++` 导入目标 |
| P0-5 | `Server/Common/include/ErrorCode.h:6` vs `CommonDef.h:9` | `class ErrorCode` 与 `namespace ErrorCode` 同名；`ErrorCode.cpp:4-16` 在类作用域里使用 `SUCCESS/DATABASE_ERROR`（属于另一命名空间）→ 编译失败；业务代码 `ErrorCode::DATABASE_ERROR` 解析到类上 → 编译失败 | 按《服务间调用与 proto 契约》1.3 把 `ErrorCode` 统一为命名空间 + 自由函数，删除类定义 |
| P0-6 | `Server/Common/include/ErrorCode.h:10` | 声明 `FromGrpcStatus(grpc::StatusCode)` 却未包含 gRPC 头，任何先包含 `ErrorCode.h` 的 TU 都编译失败 | 改为 `int32_t FromGrpcStatus(int32_t grpc_status_code)`，实现在 `.cpp` 内包含 gRPC |
| P0-7 | 8 个 `*ServiceImpl.h` 与 `.cpp`（共约 34 处 `const ::XxxRequest*`） | 使用 `::GetTowerProgressRequest` 等未限定类型名，而消息在 `namespace <package>` 内 | 头文件与实现同时加 `using namespace <package>;` 或全限定（见 5.3） |
| P0-8 | `Server/Services/TowerClimb/src/TowerClimbServiceImpl.cpp:107` | `SaveProgress(..., ::SaveProgressRequest* response)` 与头文件 `SaveProgressResponse*` 不一致；且 `override` 无法匹配 → 编译失败 | 改为 `::SaveProgressResponse* response` |
| P0-9 | 8 个服务约 20 处（如 `SkillProficiencyManager.cpp:51,71,148`、`AntiCheatManager.cpp:32,72,84,131,222`、`SteamManager.cpp:70,71,91,92,145,146`、`TradingManager.cpp:36,92,113`、`TowerClimbServiceImpl.cpp:118`） | 调用 `GetCurrentTimestamp()`，全仓无声明与定义 | 在 `Common/include/TimeUtil.h` 提供 `uint64_t GetCurrentTimestamp();`（Unix 秒），实现放 `Common/src/TimeUtil.cpp` |
| P0-10 | `Server/Common/include/DatabasePool.h:3` | `#include <mysql/mysql.h>`：Windows 的 Connector/C 头文件是 `<mysql.h>`，Linux 的 libmysqlclient 是 `<mysql/mysql.h>` → 至少一个平台失败 | 统一 `<mysql.h>`，靠 include 目录适配 |
| P0-11 | `Server/Common/include/RedisPool.h:22,26` | 使用 `std::chrono::seconds` 但未 `#include <chrono>` → 依赖包含顺序，易碎 | 增加 `#include <chrono>` |
| P0-12 | `Server/Common/CMakeLists.txt:40-45` | 链接 `OpenSSL::SSL` 但本文件没 `find_package(OpenSSL)`；单独构建 Common 时目标不存在 | 补齐 `find_package` 与 `OpenSSL::Crypto` |
| P0-13 | 全部服务 `CMakeLists.txt` | 未声明 `spdlog`、`redis++`、`nlohmann_json`、`mysql` 依赖，`Common` 的 PUBLIC 依赖也未传递到可执行文件（裸库名） | 用导入目标 + `Common` 的 PUBLIC 传递；CMake 会自动带出 |
| P1-1 | `Server/Common/src/ConfigManager.cpp:44` 等 7 处 | `config_[section][key]` 只支持两层，`service_config.json` 是三层嵌套 + `services[]` 数组 → 读不到任何配置 | 按《服务架构与模块边界》5.2 改为点分路径 + 服务查表 |
| P1-2 | `Server/Common/src/ServiceClient.cpp:14-23` | 8 个地址硬编码，配置改了不生效 | 从 `services[]` 读，失败回落默认 |
| P1-3 | `Server/Services/CharacterGrowth/src/CharacterGrowthHandler.cpp:174-181` | 缓存命中后直接返回空的 `PlayerCharacterData`，不解码 JSON → 命中缓存即返回全 0 角色 | 用 `nlohmann::json` 反序列化；或阶段 1 先禁用缓存读，只写 |
| P1-4 | `Server/Services/Steam/src/SteamManager.cpp:144-146` | `save_data` 直接拼接进 SQL，含单引号即注入/截断 | 参数化或 `EscapeString` |
| P1-5 | 交易/Tower 等 Manager | 先 `GetXxx` 再 `UpdateXxx`，两步之间无事务/条件更新，存在并发丢更新 | 改为单条条件 UPDATE 或显式事务 |
| P1-6 | `Server/Common/src/Logger.cpp:14` | 日志目录不存在时 `rotating_file_sink` 抛异常，进程直接崩 | main 中先 `create_directories`；`Initialize` 内 try/catch |
| P2-1 | `Server/Common/include/CommonDef.h:31-37` | `PlayerSession` 结构体全仓未使用 | 删除或明确用途（阶段 2 会话管理） |
| P2-2 | 8 个服务 `CMakeLists.txt` | 每个文件重复 40 行模板，易漂移 | 收敛到 `et_add_service` |
| P2-3 | `Server/Common/include/Logger.h` | 宏 `LOG_INFO` 等直接用 `Logger::Instance().GetLogger()->info`，未初始化时空指针 | `GetLogger()` 返回兜底 console logger |
| P2-4 | 客户端 `Client/Source/EndlessTower/EndlessTower.Build.cs:29,34` | `PublicDependencyModuleNames.Add("Lumen")`：`Lumen` 不是 UBT 模块（是渲染特性），客户端会报“找不到模块”；另缺 `EndlessTower.Target.cs` / `EndlessTowerEditor.Target.cs`，UE 无法生成工程；`PublicIncludePaths.Add("$(ProjectDir)/...")` 在 Build.cs 中不是有效变量（应为 `ModuleDirectory`） | 客户端不在阶段 1 范围，但需登记：删除 Lumen 模块、补 Target.cs、改用 `ModuleDirectory`、插件目录与 uproject 声明的 `FMODStudio`/`Steamworks` 必须真实存在 |

## 七、构建产物与验收

| 验收项 | 命令 | 期望 |
| --- | --- | --- |
| 配置 | `cmake --preset windows-msvc` | 无 `find_package` 失败；`build/gen/*` 出现 8 组 `*.pb.h/.pb.cc/.grpc.pb.h/.grpc.pb.cc` |
| 构建 | `cmake --build --preset windows-msvc-debug` | 产出 `CharacterGrowthService.exe` … `AntiCheatService.exe` 共 8 个 |
| 启动 | 逐个运行 `.\build\windows-msvc\Debug\TowerClimbService.exe ..\Config\service_config.json` | 日志出现 `listening on 127.0.0.1:8003`，进程常驻 |
| 契约 | `grpcurl -plaintext 127.0.0.1:8003 list` | 列出 `TowerClimbService` 的 5 个方法 |
| 健康 | `grpcurl -plaintext 127.0.0.1:8003 grpc.health.v1.Health/Check` | `SERVING` |
| 冒烟 | 调用 `GetTowerProgress` | 返回 `error_code=0`，且 MySQL `player_tower_progress` 出现该 `steam_id` 记录 |

## 八、持续集成（阶段 1 最小集）

```yaml
# Deploy/ci/build.yml（阶段 2 接入，阶段 1 可只保留在本机脚本）
steps:
  - cmake --preset windows-msvc
  - cmake --build --preset windows-msvc-release
  - ctest --test-dir build/windows-msvc -C Release   # 阶段 1 仅 1 个冒烟测试
```

阶段 1 的 CI 只做两件事：**能编译**、**8 个进程能起来并响应健康检查**。单元测试随业务逻辑补充，不阻塞骨架验收。
