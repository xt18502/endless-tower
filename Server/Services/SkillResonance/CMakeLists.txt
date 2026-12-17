cmake_minimum_required(VERSION 3.20)
project(SkillResonanceService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERVICE_SOURCES
    src/SkillResonanceServiceImpl.cpp
    src/ResonanceManager.cpp
)

set(SERVICE_HEADERS
    include/SkillResonanceServiceImpl.h
    include/ResonanceManager.h
)

add_executable(SkillResonanceService
    ${SERVICE_SOURCES}
    ${SERVICE_HEADERS}
)

target_include_directories(SkillResonanceService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(SkillResonanceService PRIVATE
    Common
    grpc++
    grpc++_reflection
    protobuf
)

target_compile_definitions(SkillResonanceService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

install(TARGETS SkillResonanceService DESTINATION bin/services)