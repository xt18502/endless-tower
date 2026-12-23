cmake_minimum_required(VERSION 3.20)
project(SeasonService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 8005：业务实现抽成静态库，供进程与单元测试共用
set(SEASON_CORE_SOURCES
    src/SeasonServiceImpl.cpp
    src/SeasonCatalog.cpp
    src/InMemorySeasonRepository.cpp
    src/MySqlSeasonRepository.cpp
    src/SeasonRepositoryFactory.cpp
)

add_library(SeasonCore STATIC ${SEASON_CORE_SOURCES})

target_include_directories(SeasonCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

# Proto：protoc 生成的 gRPC 代码静态库（Common/proto -> Common/CMakeLists.txt）
target_link_libraries(SeasonCore PUBLIC
    Common
    Proto
)

target_compile_definitions(SeasonCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(SeasonService
    src/main.cpp
)

target_link_libraries(SeasonService PRIVATE
    SeasonCore
)

target_compile_definitions(SeasonService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()

install(TARGETS SeasonService DESTINATION bin/services)
