# Common definition for the eight gRPC service executables.
#
# et_add_service(<target>
#     SOURCES <file>...
#     [DEFINES <definition>...])
#
# Every service is an independent process: it links Common (logging, config,
# pools, gRPC client), the generated proto library and gRPC itself.

function(et_add_service target)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEFINES" ${ARGN})

    if(NOT ARG_SOURCES)
        message(FATAL_ERROR "et_add_service(${target}): SOURCES is required")
    endif()

    add_executable(${target} ${ARG_SOURCES})

    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_SOURCE_DIR}/Common/include"
    )

    target_link_libraries(${target} PRIVATE
        Common
        CommonProtos
        gRPC::grpc++
        gRPC::grpc++_reflection
        protobuf::libprotobuf
    )

    if(ARG_DEFINES)
        target_compile_definitions(${target} PRIVATE ${ARG_DEFINES})
    endif()

    install(TARGETS ${target} DESTINATION bin/services)
endfunction()
