#include "ErrorCode.h"
#include <map>

std::map<int32_t, std::string> ErrorCodeHelper::error_messages_ = {
    {ErrorCode::SUCCESS, "Success"},
    {ErrorCode::FAILED, "Operation failed"},
    {ErrorCode::INVALID_PARAMETER, "Invalid parameter"},
    {ErrorCode::DATABASE_ERROR, "Database error"},
    {ErrorCode::REDIS_ERROR, "Redis error"},
    {ErrorCode::RPC_ERROR, "RPC error"},
    {ErrorCode::UNAUTHORIZED, "Unauthorized"},
    {ErrorCode::SERVICE_UNAVAILABLE, "Service unavailable"},
    {ErrorCode::INVALID_REQUEST, "Invalid request"},
    {ErrorCode::RESOURCE_NOT_FOUND, "Resource not found"},
    {ErrorCode::INSUFFICIENT_PERMISSIONS, "Insufficient permissions"}
};

std::string ErrorCodeHelper::GetErrorMessage(int32_t error_code)
{
    auto it = error_messages_.find(error_code);
    if (it != error_messages_.end())
    {
        return it->second;
    }
    return "Unknown error";
}

int32_t ErrorCodeHelper::FromGrpcStatus(grpc::StatusCode code)
{
    switch (code)
    {
        case grpc::StatusCode::OK:
            return ErrorCode::SUCCESS;
        case grpc::StatusCode::INVALID_ARGUMENT:
            return ErrorCode::INVALID_PARAMETER;
        case grpc::StatusCode::NOT_FOUND:
            return ErrorCode::RESOURCE_NOT_FOUND;
        case grpc::StatusCode::UNAUTHENTICATED:
            return ErrorCode::UNAUTHORIZED;
        case grpc::StatusCode::PERMISSION_DENIED:
            return ErrorCode::INSUFFICIENT_PERMISSIONS;
        case grpc::StatusCode::UNAVAILABLE:
            return ErrorCode::SERVICE_UNAVAILABLE;
        default:
            return ErrorCode::RPC_ERROR;
    }
}