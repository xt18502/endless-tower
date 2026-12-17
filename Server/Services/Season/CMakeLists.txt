cmake_minimum_required(VERSION 3.20)
project(SeasonService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERVICE_SOURCES
    src/SeasonServiceImpl.cpp
    src/SeasonManager.cpp
    src/LeaderboardManager.cpp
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

target_link_libraries(SeasonService PRIVATE
    Common
    grpc++
    grpc++_reflection
    protobuf
)

target_compile_definitions(SeasonService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

install(TARGETS SeasonService DESTINATION bin/services)