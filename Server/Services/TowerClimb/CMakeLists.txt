cmake_minimum_required(VERSION 3.20)
project(TowerClimbService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERVICE_SOURCES
    src/TowerClimbServiceImpl.cpp
    src/MatchmakingServiceImpl.cpp
    src/TowerGenerator.cpp
    src/TowerProgressManager.cpp
    src/main.cpp
)

set(SERVICE_HEADERS
    include/TowerClimbServiceImpl.h
    include/MatchmakingServiceImpl.h
    include/TowerGenerator.h
    include/TowerProgressManager.h
)

add_executable(TowerClimbService
    ${SERVICE_SOURCES}
    ${SERVICE_HEADERS}
)

target_include_directories(TowerClimbService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

# Proto：protoc 生成的 gRPC 代码静态库（Common/proto -> Common/CMakeLists.txt）
target_link_libraries(TowerClimbService PRIVATE
    Common
    Proto
)

target_compile_definitions(TowerClimbService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

install(TARGETS TowerClimbService DESTINATION bin/services)
