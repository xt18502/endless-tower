# Steam Web API 票据校验需要 HTTPS 客户端；系统包或 vcpkg 的 curl 都提供 CURLConfig
find_package(CURL REQUIRED)

add_executable(Gateway
    main.cpp
    src/GatewayServer.cpp
    src/HttpClient.cpp
    src/Jwt.cpp
    src/SteamTicketValidator.cpp
    src/WebSocketCodec.cpp
)

target_include_directories(Gateway PRIVATE
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(Gateway PRIVATE
    Common
    gRPC::grpc++
    CURL::libcurl
)

target_compile_definitions(Gateway PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

if(WIN32)
    target_link_libraries(Gateway PRIVATE ws2_32)
endif()

if(MSVC)
    target_compile_options(Gateway PRIVATE /utf-8 /W3)
else()
    target_compile_options(Gateway PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

install(TARGETS Gateway DESTINATION bin)
