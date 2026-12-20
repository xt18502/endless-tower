cmake_minimum_required(VERSION 3.20)

set(PROTO_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/proto)
set(PROTO_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)

set(PROTO_FILES
    anti_cheat.proto
    character_growth.proto
    combat.proto
    item.proto
    season.proto
    skill_resonance.proto
    skill_system.proto
    steam.proto
    tower_climb.proto
    trading.proto
)

set(PROTO_GENERATED_SOURCES)
set(PROTO_GENERATED_HEADERS)

foreach(PROTO_FILE IN LISTS PROTO_FILES)
    get_filename_component(PROTO_NAME ${PROTO_FILE} NAME_WE)
    set(PROTO_CC ${PROTO_GENERATED_DIR}/${PROTO_NAME}.pb.cc)
    set(PROTO_H ${PROTO_GENERATED_DIR}/${PROTO_NAME}.pb.h)
    set(GRPC_CC ${PROTO_GENERATED_DIR}/${PROTO_NAME}.grpc.pb.cc)
    set(GRPC_H ${PROTO_GENERATED_DIR}/${PROTO_NAME}.grpc.pb.h)

    add_custom_command(
        OUTPUT ${PROTO_CC} ${PROTO_H} ${GRPC_CC} ${GRPC_H}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${PROTO_GENERATED_DIR}
        COMMAND "${Protobuf_PROTOC_EXECUTABLE}"
                --proto_path=${PROTO_SOURCE_DIR}
                --cpp_out=${PROTO_GENERATED_DIR}
                --grpc_out=${PROTO_GENERATED_DIR}
                --plugin=protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>
                ${PROTO_SOURCE_DIR}/${PROTO_FILE}
        DEPENDS ${PROTO_SOURCE_DIR}/${PROTO_FILE}
                "${Protobuf_PROTOC_EXECUTABLE}"
                "${ENDLESS_PROTOC_STAMP}"
                gRPC::grpc_cpp_plugin
        COMMENT "Generating C++/gRPC code for ${PROTO_FILE}"
        VERBATIM
    )

    list(APPEND PROTO_GENERATED_SOURCES ${PROTO_CC} ${GRPC_CC})
    list(APPEND PROTO_GENERATED_HEADERS ${PROTO_H} ${GRPC_H})
endforeach()

add_library(CommonProto STATIC ${PROTO_GENERATED_SOURCES} ${PROTO_GENERATED_HEADERS})

target_include_directories(CommonProto PUBLIC
    ${PROTO_GENERATED_DIR}
    ${PROTO_SOURCE_DIR}
)

target_link_libraries(CommonProto PUBLIC
    protobuf::libprotobuf
    gRPC::grpc++
)

set(COMMON_SOURCES
    src/Logger.cpp
    src/ConfigManager.cpp
    src/DatabasePool.cpp
    src/RedisPool.cpp
    src/GrpcClient.cpp
    src/ServiceClient.cpp
    src/ErrorCode.cpp
    src/JsonHelper.cpp
    src/TimeUtil.cpp
    src/ServiceRunner.cpp
    src/Codec.cpp
    src/DataLayer.cpp
    src/SeasonReset.cpp
    src/SteamIdentity.cpp
    src/IdempotencyStore.cpp
)

set(COMMON_HEADERS
    include/Logger.h
    include/ConfigManager.h
    include/DatabasePool.h
    include/RedisPool.h
    include/GrpcClient.h
    include/ServiceClient.h
    include/ErrorCode.h
    include/JsonHelper.h
    include/CommonDef.h
    include/TimeUtil.h
    include/ServiceRunner.h
    include/Codec.h
    include/DataLayer.h
    include/SeasonReset.h
    include/SteamIdentity.h
    include/IdempotencyStore.h
)

add_library(Common STATIC ${COMMON_SOURCES} ${COMMON_HEADERS})

target_include_directories(Common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/proto
)

target_link_libraries(Common PUBLIC
    CommonProto
    gRPC::grpc++
    gRPC::grpc++_reflection
    protobuf::libprotobuf
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
    MySQLClient::MySQLClient
    RedisPlusPlus::RedisPlusPlus
)

if(TARGET spdlog::spdlog)
    target_link_libraries(Common PUBLIC spdlog::spdlog)
elseif(TARGET spdlog::spdlog_header_only)
    target_link_libraries(Common PUBLIC spdlog::spdlog_header_only)
endif()

# hiredis 由 redis-plus-plus 的内联实现直接引用，必须显式链接
if(TARGET hiredis::hiredis)
    target_link_libraries(Common PUBLIC hiredis::hiredis)
else()
    target_link_libraries(Common PUBLIC hiredis)
endif()

if(TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(Common PUBLIC nlohmann_json::nlohmann_json)
endif()

target_compile_definitions(Common PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

if(WIN32)
    target_link_libraries(Common PUBLIC wldap32 crypt32)
endif()

if(NOT MSVC)
    target_compile_options(Common PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
