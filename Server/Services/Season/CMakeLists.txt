cmake_minimum_required(VERSION 3.20)
project(SeasonService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERVICE_SOURCES
    src/SeasonServiceImpl.cpp
    src/SeasonManager.cpp
    src/LeaderboardManager.cpp
    src/main.cpp
)

set(SERVICE_HEADERS
    include/SeasonServiceImpl.h
    include/SeasonManager.h
    include/LeaderboardManager.h
)

add_executable(SeasonService
    ${SERVICE_SOURCES}
    ${SERVICE_HEADERS}
)

target_include_directories(SeasonService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

# Proto：protoc 生成的 gRPC 代码静态库（Common/proto -> Common/CMakeLists.txt）
target_link_libraries(SeasonService PRIVATE
    Common
    Proto
)

target_compile_definitions(SeasonService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

install(TARGETS SeasonService DESTINATION bin/services)
