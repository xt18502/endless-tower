cmake_minimum_required(VERSION 3.20)
project(SteamService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERVICE_SOURCES
    src/SteamServiceImpl.cpp
    src/SteamManager.cpp
    src/main.cpp
)

set(SERVICE_HEADERS
    include/SteamServiceImpl.h
    include/SteamManager.h
)

add_executable(SteamService
    ${SERVICE_SOURCES}
    ${SERVICE_HEADERS}
)

target_include_directories(SteamService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

# Proto：protoc 生成的 gRPC 代码静态库（Common/proto -> Common/CMakeLists.txt）
target_link_libraries(SteamService PRIVATE
    Common
    Proto
)

target_compile_definitions(SteamService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
    STEAM_ENABLED
)

install(TARGETS SteamService DESTINATION bin/services)
