# 统一的微服务可执行目标定义，避免 10 个服务重复同一段样板
function(add_endless_service target)
    cmake_parse_arguments(ARG "" "" "SOURCES;HEADERS" ${ARGN})

    if(NOT ARG_SOURCES)
        message(FATAL_ERROR "add_endless_service(${target}) requires SOURCES")
    endif()

    add_executable(${target} ${ARG_SOURCES} ${ARG_HEADERS})

    target_include_directories(${target} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )

    target_link_libraries(${target} PRIVATE
        Common
        gRPC::grpc++
    )

    target_compile_definitions(${target} PRIVATE
        _CRT_SECURE_NO_WARNINGS
        WIN32_LEAN_AND_MEAN
    )

    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /W3)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()

    install(TARGETS ${target} DESTINATION bin/services)
endfunction()
