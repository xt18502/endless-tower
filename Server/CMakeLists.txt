cmake_minimum_required(VERSION 3.20)
project(EndlessTowerServer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_TESTS "Build tests" OFF)
option(BUILD_EXAMPLES "Build examples" OFF)

if(BUILD_TESTS)
    enable_testing()
endif()

find_package(Protobuf REQUIRED)
find_package(gRPC CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
find_package(spdlog CONFIG QUIET)
find_package(nlohmann_json CONFIG QUIET)

# ---------------- 第三方依赖 ----------------
# MySQL / MariaDB 客户端（MySQL 8.0 与 MariaDB Connector/C 头文件路径一致）
find_package(PkgConfig QUIET)
find_path(MYSQL_INCLUDE_DIR mysql/mysql.h)
find_library(MYSQL_LIBRARY NAMES mysqlclient mariadb libmysql)
if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_LIBRARY)
    message(FATAL_ERROR "MySQL client library not found (need mysql/mysql.h and libmysqlclient/libmariadb)")
endif()
if(NOT TARGET MySQL::MySQL)
    add_library(MySQL::MySQL UNKNOWN IMPORTED)
    set_target_properties(MySQL::MySQL PROPERTIES
        IMPORTED_LOCATION "${MYSQL_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${MYSQL_INCLUDE_DIR}")
endif()

# redis++（Redis 客户端）
find_path(REDIS_PLUS_PLUS_INCLUDE_DIR sw/redis++/redis++.h)
find_library(REDIS_PLUS_PLUS_LIBRARY NAMES redis++ redis++_static)
if(NOT REDIS_PLUS_PLUS_INCLUDE_DIR OR NOT REDIS_PLUS_PLUS_LIBRARY)
    message(FATAL_ERROR "redis++ not found (need sw/redis++/redis++.h and libredis++)")
endif()
if(NOT TARGET redis++::redis++)
    add_library(redis++::redis++ UNKNOWN IMPORTED)
    set_target_properties(redis++::redis++ PROPERTIES
        IMPORTED_LOCATION "${REDIS_PLUS_PLUS_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${REDIS_PLUS_PLUS_INCLUDE_DIR}")
endif()

# redis++ 依赖 hiredis
find_library(HIREDIS_LIBRARY NAMES hiredis)
if(HIREDIS_LIBRARY)
    target_link_libraries(redis++::redis++ INTERFACE ${HIREDIS_LIBRARY})
endif()

if(spdlog_FOUND)
    set(SPDLOG_TARGET spdlog::spdlog)
else()
    find_path(SPDLOG_INCLUDE_DIR spdlog/spdlog.h REQUIRED)
    find_library(SPDLOG_LIBRARY NAMES spdlog REQUIRED)
    add_library(spdlog::spdlog UNKNOWN IMPORTED)
    set_target_properties(spdlog::spdlog PROPERTIES
        IMPORTED_LOCATION "${SPDLOG_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${SPDLOG_INCLUDE_DIR}")
    set(SPDLOG_TARGET spdlog::spdlog)
endif()

include_directories(
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Services
)

# ---------------- 服务进程 ----------------
# V2 服务边界（端口固定 8001-8008）：
#   8001 CharacterGrowthService
#   8002 SkillSystemService（只注册 SkillSystemService；SkillResonanceService 已退役）
#   8003 TowerClimbService
#   8004 ItemService（原 SkillResonanceService 端口，改为道具/背包服务）
#   8005 SeasonService
#   8006 TradingService（目标：CosmeticService，见 cosmetic.proto 与 M-V2-07/08）
#   8007 SteamService
#   8008 AntiCheatService
add_subdirectory(Common)
add_subdirectory(Services/CharacterGrowth)
add_subdirectory(Services/SkillSystem)
add_subdirectory(Services/TowerClimb)
add_subdirectory(Services/Item)
add_subdirectory(Services/Season)
add_subdirectory(Services/Trading)
add_subdirectory(Services/Steam)
add_subdirectory(Services/AntiCheat)

message(STATUS "Endless Tower Server Build Configuration")
message(STATUS "  Protocol: gRPC")
message(STATUS "  Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ Standard: ${CMAKE_CXX_STANDARD}")
