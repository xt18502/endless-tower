cmake_minimum_required(VERSION 3.20)
project(Common VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Protobuf REQUIRED)
find_package(gRPC CONFIG REQUIRED)

# ---------------- proto -> protoc 生成 ----------------
set(PROTO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/proto)
set(PROTO_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${PROTO_GENERATED_DIR})

file(GLOB PROTO_FILES CONFIGURE_DEPENDS ${PROTO_DIR}/*.proto)

set(PROTO_GENERATED_SOURCES)
foreach(PROTO_FILE ${PROTO_FILES})
    get_filename_component(PROTO_NAME ${PROTO_FILE} NAME_WE)

    set(PROTO_HEADERS
        ${PROTO_GENERATED_DIR}/${PROTO_NAME}.pb.h
        ${PROTO_GENERATED_DIR}/${PROTO_NAME}.grpc.pb.h
    )
    set(PROTO_SOURCES
        ${PROTO_GENERATED_DIR}/${PROTO_NAME}.pb.cc
        ${PROTO_GENERATED_DIR}/${PROTO_NAME}.grpc.pb.cc
    )

    add_custom_command(
        OUTPUT ${PROTO_SOURCES} ${PROTO_HEADERS}
        COMMAND protobuf::protoc
        ARGS --proto_path=${PROTO_DIR}
             --cpp_out=${PROTO_GENERATED_DIR}
             --grpc_out=${PROTO_GENERATED_DIR}
             --plugin=protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>
             ${PROTO_FILE}
        DEPENDS ${PROTO_FILE} protobuf::protoc gRPC::grpc_cpp_plugin
        COMMENT "Generating gRPC sources from ${PROTO_NAME}.proto"
        VERBATIM
    )

    list(APPEND PROTO_GENERATED_SOURCES ${PROTO_SOURCES} ${PROTO_HEADERS})
endforeach()

add_library(Proto STATIC ${PROTO_GENERATED_SOURCES})
target_include_directories(Proto PUBLIC ${PROTO_GENERATED_DIR})
target_link_libraries(Proto PUBLIC
    protobuf::libprotobuf
    gRPC::grpc++
)

# ---------------- 公共基础设施 ----------------
set(COMMON_SOURCES
    src/Logger.cpp
    src/ConfigManager.cpp
    src/DatabasePool.cpp
    src/RedisPool.cpp
    src/GrpcClient.cpp
    src/ServiceClient.cpp
    src/ServiceRunner.cpp
    src/ErrorCode.cpp
    src/JsonHelper.cpp
    src/GrpcItemConsumeClient.cpp
    src/TowerGateCatalog.cpp
)

set(COMMON_HEADERS
    include/Logger.h
    include/ConfigManager.h
    include/DatabasePool.h
    include/RedisPool.h
    include/GrpcClient.h
    include/ServiceClient.h
    include/ServiceRunner.h
    include/ErrorCode.h
    include/JsonHelper.h
    include/CommonDef.h
    include/IItemConsumer.h
    include/GrpcItemConsumeClient.h
    include/TowerGateCatalog.h
)

add_library(Common STATIC ${COMMON_SOURCES} ${COMMON_HEADERS})

target_include_directories(Common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/proto
)

target_link_libraries(Common PUBLIC
    Proto
    gRPC::grpc++
    gRPC::grpc++_reflection
    protobuf::libprotobuf
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
    ${SPDLOG_TARGET}
    nlohmann_json::nlohmann_json
    redis++::redis++
    MySQL::MySQL
)

if(WIN32)
    target_link_libraries(Common PUBLIC
        wldap32
        crypt32
    )
endif()

target_compile_definitions(Common PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)
