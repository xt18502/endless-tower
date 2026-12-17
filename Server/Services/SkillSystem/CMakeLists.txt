cmake_minimum_required(VERSION 3.20)
project(SkillSystemService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERVICE_SOURCES
    src/SkillSystemServiceImpl.cpp
    src/SkillManager.cpp
    src/SkillProficiencyManager.cpp
)

set(SERVICE_HEADERS
    include/SkillSystemServiceImpl.h
    include/SkillManager.h
    include/SkillProficiencyManager.h
)

add_executable(SkillSystemService
    ${SERVICE_SOURCES}
    ${SERVICE_HEADERS}
)

target_include_directories(SkillSystemService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(SkillSystemService PRIVATE
    Common
    grpc++
    grpc++_reflection
    protobuf
)

target_compile_definitions(SkillSystemService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

install(TARGETS SkillSystemService DESTINATION bin/services)