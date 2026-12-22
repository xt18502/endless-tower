cmake_minimum_required(VERSION 3.20)
project(TowerClimbService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 业务实现抽成静态库，供 8003 进程与单元测试共用
set(TOWER_CORE_SOURCES
    src/TowerClimbServiceImpl.cpp
    src/MatchmakingServiceImpl.cpp
    src/TowerGenerator.cpp
    src/TowerProgressManager.cpp
    src/InMemoryMatchmakingRepository.cpp
    src/MySqlMatchmakingRepository.cpp
    src/MatchmakingRepositoryFactory.cpp
)

set(TOWER_CORE_HEADERS
    include/TowerClimbServiceImpl.h
    include/MatchmakingServiceImpl.h
    include/MatchmakingTypes.h
    include/IMatchmakingRepository.h
    include/InMemoryMatchmakingRepository.h
    include/MySqlMatchmakingRepository.h
    include/MatchmakingRepositoryFactory.h
    include/TowerGenerator.h
    include/TowerProgressManager.h
)

add_library(TowerClimbCore STATIC
    ${TOWER_CORE_SOURCES}
    ${TOWER_CORE_HEADERS}
)

target_include_directories(TowerClimbCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(TowerClimbCore PUBLIC
    Common
    Proto
)

target_compile_definitions(TowerClimbCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(TowerClimbService
    src/main.cpp
)

target_link_libraries(TowerClimbService PRIVATE
    TowerClimbCore
)

install(TARGETS TowerClimbService DESTINATION bin/services)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()
