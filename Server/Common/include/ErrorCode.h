#pragma once

#include "CommonDef.h"

#include <grpcpp/grpcpp.h>

#include <string>

// 通用错误码与业务错误码常量统一在 CommonDef.h 的 ErrorCode 命名空间，
// 这里补充分级错误文案与 gRPC 状态码映射，避免与命名空间同名冲突。
namespace ErrorCode
{
    std::string GetErrorMessage(int32_t error_code);
    int32_t FromGrpcStatus(grpc::StatusCode code);
}
