#pragma once

#include <string>
#include <map>

class ErrorCode
{
public:
    static std::string GetErrorMessage(int32_t error_code);
    static int32_t FromGrpcStatus(grpc::StatusCode code);

private:
    static std::map<int32_t, std::string> error_messages_;
};