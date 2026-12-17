cmake_minimum_required(VERSION 3.20)
project(CharacterGrowthService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERVICE_SOURCES
    src/CharacterGrowthServiceImpl.cpp
    src/CharacterGrowthHandler.cpp
    src/LevelManager.cpp
    src/AttributeManager.cpp
)

set(SERVICE_HEADERS
    include/CharacterGrowthServiceImpl.h
    include/CharacterGrowthHandler.h
    include/LevelManager.h
    include/AttributeManager.h
)

add_executable(CharacterGrowthService
    ${SERVICE_SOURCES}
    ${SERVICE_HEADERS}
)

target_include_directories(CharacterGrowthService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(CharacterGrowthService PRIVATE
    Common
    grpc++
    grpc++_reflection
    protobuf
)

target_compile_definitions(CharacterGrowthService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

install(TARGETS CharacterGrowthService DESTINATION bin/services)