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
)

set(COMMON_PROTOS
    anti_cheat.proto
    character_growth.proto
    season.proto
    skill_resonance.proto
    skill_system.proto
    steam.proto
    tower_climb.proto
    trading.proto
)

# Generated protobuf/gRPC stubs shared by every service.
et_add_proto_library(CommonProtos "${CMAKE_CURRENT_SOURCE_DIR}/proto" ${COMMON_PROTOS})

add_library(Common STATIC ${COMMON_SOURCES} ${COMMON_HEADERS})

target_include_directories(Common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(Common PUBLIC
    CommonProtos
    gRPC::grpc++
    gRPC::grpc++_reflection
    protobuf::libprotobuf
    OpenSSL::SSL
    MySQL::MySQL
    spdlog::spdlog
    nlohmann_json::nlohmann_json
    redis++::redis++
)

if(WIN32)
    target_link_libraries(Common PUBLIC
        ZLIB::ZLIB
        wldap32
        crypt32
    )
    target_compile_definitions(Common PUBLIC
        _CRT_SECURE_NO_WARNINGS
        WIN32_LEAN_AND_MEAN
    )
endif()
