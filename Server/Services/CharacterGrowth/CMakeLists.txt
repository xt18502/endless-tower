cmake_minimum_required(VERSION 3.20)
project(CharacterGrowthService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 业务实现抽成静态库，供 8001 进程与单元测试共用
set(CHARACTER_CORE_SOURCES
    src/CharacterGrowthServiceImpl.cpp
    src/CharacterGrowthHandler.cpp
    src/LevelManager.cpp
    src/AttributeManager.cpp
    src/InMemoryBreakthroughRepository.cpp
    src/MySqlBreakthroughRepository.cpp
    src/BreakthroughRepositoryFactory.cpp
)

set(CHARACTER_CORE_HEADERS
    include/CharacterGrowthServiceImpl.h
    include/CharacterGrowthHandler.h
    include/LevelManager.h
    include/AttributeManager.h
    include/BreakthroughTypes.h
    include/IBreakthroughRepository.h
    include/InMemoryBreakthroughRepository.h
    include/MySqlBreakthroughRepository.h
    include/BreakthroughRepositoryFactory.h
)

add_library(CharacterGrowthCore STATIC
    ${CHARACTER_CORE_SOURCES}
    ${CHARACTER_CORE_HEADERS}
)

target_include_directories(CharacterGrowthCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(CharacterGrowthCore PUBLIC
    Common
    Proto
)

target_compile_definitions(CharacterGrowthCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(CharacterGrowthService
    src/main.cpp
)

target_link_libraries(CharacterGrowthService PRIVATE
    CharacterGrowthCore
)

install(TARGETS CharacterGrowthService DESTINATION bin/services)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()
