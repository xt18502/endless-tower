# Protobuf / gRPC code generation helpers.
#
# et_add_proto_library(<target> <proto_dir> <proto>...)
#   Generates <name>.pb.{h,cc} and <name>.grpc.pb.{h,cc} into
#   ${CMAKE_CURRENT_BINARY_DIR}/generated and builds them into a static library.
#   The generated directory and the proto directory are exported as PUBLIC
#   include directories, so dependents can #include "<name>.grpc.pb.h".

if(Protobuf_PROTOC_EXECUTABLE)
    get_filename_component(_protoc_dir "${Protobuf_PROTOC_EXECUTABLE}" DIRECTORY)
endif()
find_program(ET_GRPC_CPP_PLUGIN
    NAMES grpc_cpp_plugin
    HINTS "${_protoc_dir}"
)
if(NOT ET_GRPC_CPP_PLUGIN)
    message(FATAL_ERROR "grpc_cpp_plugin not found; install the gRPC C++ plugin (e.g. protobuf-compiler-grpc)")
endif()

function(et_add_proto_library target proto_dir)
    set(_out_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
    file(MAKE_DIRECTORY "${_out_dir}")

    set(_generated_sources)
    foreach(_proto IN LISTS ARGN)
        get_filename_component(_proto_abs "${proto_dir}/${_proto}" ABSOLUTE)
        get_filename_component(_proto_name "${_proto}" NAME_WE)

        set(_pb_cc "${_out_dir}/${_proto_name}.pb.cc")
        set(_grpc_cc "${_out_dir}/${_proto_name}.grpc.pb.cc")

        add_custom_command(
            OUTPUT "${_out_dir}/${_proto_name}.pb.h" "${_pb_cc}"
                   "${_out_dir}/${_proto_name}.grpc.pb.h" "${_grpc_cc}"
            COMMAND "${Protobuf_PROTOC_EXECUTABLE}"
                    "--proto_path=${proto_dir}"
                    "--cpp_out=${_out_dir}"
                    "--grpc_out=${_out_dir}"
                    "--plugin=protoc-gen-grpc=${ET_GRPC_CPP_PLUGIN}"
                    "${_proto_abs}"
            DEPENDS "${_proto_abs}" "${ET_GRPC_CPP_PLUGIN}"
            COMMENT "protoc ${_proto}"
            VERBATIM
        )

        list(APPEND _generated_sources "${_pb_cc}" "${_grpc_cc}")
    endforeach()

    add_library(${target} STATIC ${_generated_sources})
    target_include_directories(${target} PUBLIC
        "${_out_dir}"
        "${proto_dir}"
    )
    target_link_libraries(${target} PUBLIC
        protobuf::libprotobuf
        gRPC::grpc++
    )
endfunction()
