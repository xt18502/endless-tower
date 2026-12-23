cmake_minimum_required(VERSION 3.20)
project(SteamService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 8007：业务实现抽成静态库，供进程与单元测试共用
set(STEAM_CORE_SOURCES
    src/SteamServiceImpl.cpp
    src/SteamCallGuard.cpp
    src/SteamGateway.cpp
    src/InMemorySteamRepository.cpp
    src/MySqlSteamRepository.cpp
    src/SteamRepositoryFactory.cpp
)

add_library(SteamCore STATIC ${STEAM_CORE_SOURCES})

target_include_directories(SteamCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

# Proto：protoc 生成的 gRPC 代码静态库（Common/proto -> Common/CMakeLists.txt）
target_link_libraries(SteamCore PUBLIC
    Common
    Proto
)

target_compile_definitions(SteamCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(SteamService
    src/main.cpp
)

target_link_libraries(SteamService PRIVATE
    SteamCore
)

target_compile_definitions(SteamService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
    STEAM_ENABLED
)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()

install(TARGETS SteamService DESTINATION bin/services)
