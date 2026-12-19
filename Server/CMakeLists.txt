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

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(Protobuf REQUIRED)
find_package(gRPC CONFIG REQUIRED)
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
# Debian/Ubuntu 的 libmariadb-dev 把头文件装在 include/mariadb 下，一并支持
find_path(MYSQL_INCLUDE_DIR NAMES mysql/mysql.h mysql.h mariadb/mysql.h)
find_library(MYSQL_CLIENT_LIBRARY NAMES mysqlclient mariadb libmysql mysql)
if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_CLIENT_LIBRARY)
    message(FATAL_ERROR "MySQL client library not found, install default-libmysqlclient-dev or use vcpkg")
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
message(STATUS "  Protobuf: ${Protobuf_VERSION}")
message(STATUS "  gRPC: ${gRPC_VERSION}")
