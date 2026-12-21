cmake_minimum_required(VERSION 3.20)
project(EndlessTowerServer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_TESTS "Build tests" OFF)
option(BUILD_EXAMPLES "Build examples" OFF)
option(ET_BUILD_SERVICES "Build the eight gRPC service executables" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Debian/Ubuntu ship hiredis as HiredisConfig.cmake while redis-plus-plus looks
# for a lowercase `hiredis` package; the shim bridges that naming difference.
if(UNIX)
    list(APPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/shims")
endif()

include(ProtoGen)
include(ServiceHelpers)

find_package(Protobuf REQUIRED)
find_package(gRPC CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(MySQL REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(redis++ CONFIG REQUIRED)

if(WIN32)
    find_package(ZLIB REQUIRED)
endif()

include_directories(
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Services
)

add_subdirectory(Common)

if(ET_BUILD_SERVICES)
    add_subdirectory(Services/CharacterGrowth)
    add_subdirectory(Services/SkillSystem)
    add_subdirectory(Services/TowerClimb)
    add_subdirectory(Services/SkillResonance)
    add_subdirectory(Services/Season)
    add_subdirectory(Services/Trading)
    add_subdirectory(Services/Steam)
    add_subdirectory(Services/AntiCheat)
endif()

message(STATUS "Endless Tower Server Build Configuration")
message(STATUS "  Protocol: gRPC")
message(STATUS "  Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "  Protobuf: ${Protobuf_VERSION} (${Protobuf_PROTOC_EXECUTABLE})")
message(STATUS "  gRPC plugin: ${ET_GRPC_CPP_PLUGIN}")
message(STATUS "  Services: ${ET_BUILD_SERVICES}")
