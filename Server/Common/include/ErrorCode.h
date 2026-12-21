#pragma once

#include <grpcpp/grpcpp.h>
#include "CommonDef.h"
#include <string>
#include <map>

class ErrorCodeHelper
{
public:
    static std::string GetErrorMessage(int32_t error_code);
    static int32_t FromGrpcStatus(grpc::StatusCode code);

private:
    static std::map<int32_t, std::string> error_messages_;
};