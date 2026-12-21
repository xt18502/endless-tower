#pragma once

#include <grpcpp/grpcpp.h>

#include <string>

// 8004 写接口的调用方校验：
// - 必须携带 x-endless-caller 头且属于内部服务白名单；
// - 配置了内部 token（security.internal_token / ENDLESS_TOWER_INTERNAL_TOKEN）时，
//   x-endless-token 必须与之一致；
// 客户端直连（无元数据）一律返回 CALLER_NOT_ALLOWED。
class ItemCallGuard
{
public:
    static constexpr const char* kCallerMetadata = "x-endless-caller";
    static constexpr const char* kTokenMetadata = "x-endless-token";
    static constexpr const char* kRejectedReason = "CALLER_NOT_ALLOWED";

    explicit ItemCallGuard(std::string internal_token);

    bool IsInternalCall(grpc::ServerContext* context) const;
    std::string CallerName(grpc::ServerContext* context) const;

    bool RequiresToken() const { return !internal_token_.empty(); }

private:
    std::string internal_token_;
};
