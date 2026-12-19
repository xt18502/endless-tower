cmake_minimum_required(VERSION 3.20)
project(EndlessTowerServer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(BUILD_TESTS "Build tests" OFF)

# GCC 13 在 -O2 下会对 Ubuntu 24.04 自带的 fmt 9 误报 array-bounds / stringop-overflow
# （fmt 上游已知误报），只对该编译器版本关闭，避免把真正的越界问题一起静默。
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 13)
    add_compile_options(-Wno-array-bounds -Wno-stringop-overflow)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(Protobuf REQUIRED)
if(DEFINED Protobuf_VERSION AND Protobuf_VERSION VERSION_LESS 3.12)
    message(FATAL_ERROR
        "protobuf 版本过低：${Protobuf_VERSION}，最低要求 3.12。\n"
        "Debian/Ubuntu 请安装 libprotobuf-dev protobuf-compiler；"
        "老发行版建议改用 linux-vcpkg 预设。")
endif()

# ---------------------------------------------------------------- gRPC 探测
# 优先使用 CMake config（Debian 12+/Ubuntu 24.04 提供）；
# Ubuntu 22.04 的 libgrpc++-dev 只有 pkg-config，没有 gRPCConfig.cmake，这里做回退。
find_package(gRPC CONFIG QUIET)
if(NOT gRPC_FOUND)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(GRPCPP QUIET IMPORTED_TARGET grpc++)
    endif()
    if(NOT GRPCPP_FOUND)
        message(FATAL_ERROR
            "找不到 gRPC（既没有 CMake config，也没有 pkg-config 的 grpc++）。\n"
            "Debian/Ubuntu: sudo apt install libgrpc++-dev protobuf-compiler-grpc\n"
            "或使用 linux-vcpkg 预设。")
    endif()

    # 用 INTERFACE IMPORTED 包一层，避免 ALIAS 在子目录中的可见性问题
    if(NOT TARGET gRPC::grpc++)
        add_library(gRPC::grpc++ INTERFACE IMPORTED)
        set_target_properties(gRPC::grpc++ PROPERTIES
            INTERFACE_LINK_LIBRARIES PkgConfig::GRPCPP)
    endif()

    if(NOT TARGET gRPC::grpc++_reflection)
        find_library(GRPC_REFLECTION_LIBRARY NAMES grpc++_reflection
            HINTS ${GRPCPP_LIBRARY_DIRS} /usr/lib /usr/local/lib)
        if(NOT GRPC_REFLECTION_LIBRARY)
            message(FATAL_ERROR "找不到 libgrpc++_reflection，安装 libgrpc++-dev 或改用 linux-vcpkg 预设")
        endif()
        add_library(gRPC::grpc++_reflection UNKNOWN IMPORTED)
        set_target_properties(gRPC::grpc++_reflection PROPERTIES
            IMPORTED_LOCATION "${GRPC_REFLECTION_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${GRPCPP_INCLUDE_DIRS}")
    endif()

    if(NOT TARGET gRPC::grpc_cpp_plugin)
        find_program(GRPC_CPP_PLUGIN_EXECUTABLE NAMES grpc_cpp_plugin)
        if(NOT GRPC_CPP_PLUGIN_EXECUTABLE)
            message(FATAL_ERROR "找不到 grpc_cpp_plugin，安装 protobuf-compiler-grpc")
        endif()
        add_executable(gRPC::grpc_cpp_plugin IMPORTED)
        set_target_properties(gRPC::grpc_cpp_plugin PROPERTIES
            IMPORTED_LOCATION "${GRPC_CPP_PLUGIN_EXECUTABLE}")
    endif()

    set(gRPC_VERSION "${GRPCPP_VERSION}")
    message(STATUS "gRPC: 系统未提供 CMake config，已回退到 pkg-config（${GRPCPP_VERSION}）")
endif()

# 服务端身份拦截器依赖 grpc::ServerBuilder::experimental()（gRPC >= 1.31 才有）。
# 用编译探测代替版本号猜测，老发行版会在 configure 阶段给出可执行的报错。
include(CheckCXXSourceCompiles)
set(_endless_saved_required_libraries "${CMAKE_REQUIRED_LIBRARIES}")
set(_endless_saved_required_includes "${CMAKE_REQUIRED_INCLUDES}")
set(CMAKE_REQUIRED_LIBRARIES gRPC::grpc++)
if(GRPCPP_FOUND)
    list(APPEND CMAKE_REQUIRED_INCLUDES ${GRPCPP_INCLUDE_DIRS})
endif()
check_cxx_source_compiles("
#include <grpcpp/server_builder.h>
int main() {
    grpc::ServerBuilder builder;
    auto experimental = builder.experimental();
    (void)experimental;
    return 0;
}" ENDLESS_TOWER_HAVE_GRPC_INTERCEPTORS)
set(CMAKE_REQUIRED_LIBRARIES "${_endless_saved_required_libraries}")
set(CMAKE_REQUIRED_INCLUDES "${_endless_saved_required_includes}")

if(NOT ENDLESS_TOWER_HAVE_GRPC_INTERCEPTORS)
    message(FATAL_ERROR
        "gRPC 版本过旧：没有 grpc::ServerBuilder::experimental()（服务端拦截器 API）。\n"
        "当前 gRPC: ${gRPC_VERSION}（Ubuntu 22.04 自带 1.30.2 不支持；libgrpc++-dev 也没有 CMake config）。\n"
        "解决方案（任选其一）：\n"
        "  1) 升级到 Ubuntu 24.04+ / Debian 12+ 后重跑 Deploy/dev_wsl_setup.sh；\n"
        "  2) 使用 linux-vcpkg 预设（vcpkg 安装 gRPC >= 1.51）；\n"
        "  3) 自行编译安装 gRPC >= 1.51 并设置 CMAKE_PREFIX_PATH。\n"
        "详细环境信息可执行 Deploy/dev_wsl_diagnose.sh。")
endif()

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

find_package(nlohmann_json CONFIG QUIET)
if(NOT nlohmann_json_FOUND)
    find_path(NLOHMANN_JSON_INCLUDE_DIR nlohmann/json.hpp)
    if(NOT NLOHMANN_JSON_INCLUDE_DIR)
        message(FATAL_ERROR "nlohmann/json.hpp not found, install nlohmann-json3-dev or use vcpkg")
    endif()
endif()

find_package(spdlog CONFIG QUIET)
if(NOT spdlog_FOUND)
    find_path(SPDLOG_INCLUDE_DIR spdlog/spdlog.h)
    if(NOT SPDLOG_INCLUDE_DIR)
        message(FATAL_ERROR "spdlog headers not found, install libspdlog-dev or use vcpkg")
    endif()
endif()

# MySQL 客户端没有官方 CMake config，这里用 imported target 统一封装
# Debian/Ubuntu 的 libmariadb-dev 把头文件装在 include/mariadb 下，一并支持；
# 找不到时回退到 mysql_config / mariadb_config 给出的路径（Ubuntu 22.04 只有 mariadb_config）
find_path(MYSQL_INCLUDE_DIR NAMES mysql/mysql.h mysql.h mariadb/mysql.h)
find_library(MYSQL_CLIENT_LIBRARY NAMES mysqlclient mariadb libmysql mysql)
if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_CLIENT_LIBRARY)
    find_program(MYSQL_CONFIG_EXECUTABLE NAMES mysql_config mariadb_config)
    if(MYSQL_CONFIG_EXECUTABLE)
        execute_process(COMMAND "${MYSQL_CONFIG_EXECUTABLE}" --variable=pkgincludedir
            OUTPUT_VARIABLE _mysql_include_hint OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        execute_process(COMMAND "${MYSQL_CONFIG_EXECUTABLE}" --variable=pkglibdir
            OUTPUT_VARIABLE _mysql_library_hint OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        find_path(MYSQL_INCLUDE_DIR NAMES mysql/mysql.h mariadb/mysql.h
            HINTS "${_mysql_include_hint}" /usr/include/mariadb)
        find_library(MYSQL_CLIENT_LIBRARY NAMES mariadb mysqlclient libmysql mysql
            HINTS "${_mysql_library_hint}")
        if(MYSQL_INCLUDE_DIR AND MYSQL_CLIENT_LIBRARY)
            message(STATUS "MySQL client: 使用 ${MYSQL_CONFIG_EXECUTABLE} 提供的路径")
        endif()
    endif()
endif()
if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_CLIENT_LIBRARY)
    message(FATAL_ERROR
        "MySQL client library not found.\n"
        "Debian/Ubuntu: sudo apt install libmariadb-dev（或 default-libmysqlclient-dev）\n"
        "或使用 linux-vcpkg 预设。")
endif()
if(NOT MYSQL_CONFIG_EXECUTABLE)
    find_program(MYSQL_CONFIG_EXECUTABLE NAMES mysql_config mariadb_config)
endif()
if(MYSQL_CONFIG_EXECUTABLE)
    execute_process(COMMAND "${MYSQL_CONFIG_EXECUTABLE}" --version
        OUTPUT_VARIABLE MYSQL_CLIENT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
add_library(MySQLClient::MySQLClient UNKNOWN IMPORTED)
set_target_properties(MySQLClient::MySQLClient PROPERTIES
    IMPORTED_LOCATION "${MYSQL_CLIENT_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${MYSQL_INCLUDE_DIR}"
)

# redis-plus-plus（sw/redis++/redis++.h）
find_path(REDIS_PLUS_PLUS_INCLUDE_DIR NAMES sw/redis++/redis++.h)
find_library(REDIS_PLUS_PLUS_LIBRARY NAMES redis++)
if(NOT REDIS_PLUS_PLUS_INCLUDE_DIR OR NOT REDIS_PLUS_PLUS_LIBRARY)
    message(FATAL_ERROR "redis-plus-plus not found, install redis++ (vcpkg: redis-plus-plus) ")
endif()
add_library(RedisPlusPlus::RedisPlusPlus UNKNOWN IMPORTED)
set_target_properties(RedisPlusPlus::RedisPlusPlus PROPERTIES
    IMPORTED_LOCATION "${REDIS_PLUS_PLUS_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${REDIS_PLUS_PLUS_INCLUDE_DIR}"
)

include(AddEndlessService)

include_directories(
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Services
)

add_subdirectory(Common)

add_subdirectory(Services/CharacterGrowth)
add_subdirectory(Services/SkillSystem)
add_subdirectory(Services/TowerClimb)
add_subdirectory(Services/SkillResonance)
add_subdirectory(Services/Season)
add_subdirectory(Services/Trading)
add_subdirectory(Services/Steam)
add_subdirectory(Services/AntiCheat)
add_subdirectory(Services/Item)
add_subdirectory(Gateway)

message(STATUS "Endless Tower Server Build Configuration")
message(STATUS "  Protocol: gRPC")
message(STATUS "  Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "  Compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Protobuf: ${Protobuf_VERSION}")
message(STATUS "  gRPC: ${gRPC_VERSION}")
message(STATUS "  MySQL client: ${MYSQL_CLIENT_VERSION} (${MYSQL_CLIENT_LIBRARY})")
message(STATUS "  redis-plus-plus: ${REDIS_PLUS_PLUS_LIBRARY}")
