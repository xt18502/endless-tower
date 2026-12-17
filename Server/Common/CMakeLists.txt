cmake_minimum_required(VERSION 3.20)
project(Common VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Protobuf REQUIRED)
find_package(gRPC CONFIG REQUIRED)

set(COMMON_SOURCES
    src/Logger.cpp
    src/ConfigManager.cpp
    src/DatabasePool.cpp
    src/RedisPool.cpp
    src/GrpcClient.cpp
    src/ServiceClient.cpp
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
    include/ErrorCode.h
    include/JsonHelper.h
    include/CommonDef.h
)

add_library(Common STATIC ${COMMON_SOURCES} ${COMMON_HEADERS})

target_include_directories(Common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/proto
)

target_link_libraries(Common PUBLIC
    grpc++
    grpc++_reflection
    protobuf
    OpenSSL::SSL
)

if(WIN32)
    target_link_libraries(Common PUBLIC
        ZLIB::ZLIB
        wldap32
        crypt32
    )
endif()

target_compile_definitions(Common PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)