cmake_minimum_required(VERSION 3.20)
project(EndlessTowerServer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_TESTS "Build tests" OFF)
option(BUILD_EXAMPLES "Build examples" OFF)

find_package(Protobuf REQUIRED)
find_package(gRPC CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(MySQL REQUIRED)
find_package(nlohmann_json CONFIG)

if(WIN32)
    find_package(ZLIB REQUIRED)
endif()

set(GRPC_LIBRARIES
    grpc++
    grpc++_reflection
    protobuf
)

include_directories(
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Services
)

add_subdirectory(Common)
add_subdirectory(Services/CharacterGrowth)
add_subdirectory(Services/SkillSystem)
add_subdirectory(Services/TowerClimb)
add_subdirectory(Services/SkillResonance)
add_subdirectory(Services/Season)
add_subdirectory(Services/Trading)
add_subdirectory(Services/Steam)
add_subdirectory(Services/AntiCheat)

message(STATUS "Endless Tower Server Build Configuration")
message(STATUS "  Protocol: gRPC")
message(STATUS "  Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ Standard: ${CMAKE_CXX_STANDARD}")