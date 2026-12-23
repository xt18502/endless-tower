#pragma once

#include <grpcpp/grpcpp.h>

#include <string>

// 8006 写接口的调用方校验（Grant/Revoke/Sync/Reconcile/ApplyRefund）：
// - 必须携带 x-endless-caller 且属于内部服务/回调白名单；
// - 配置了内部 token 时 x-endless-token 必须一致；
// - 客户端直连（无元数据）一律拒绝。
class CosmeticCallGuard
{
public:
    static constexpr const char* kCallerMetadata = "x-endless-caller";
    static constexpr const char* kTokenMetadata = "x-endless-token";
    static constexpr const char* kRejectedReason = "CALLER_NOT_ALLOWED";

    explicit CosmeticCallGuard(std::string internal_token);

    bool IsAllowedCall(grpc::ServerContext* context) const;
    std::string CallerName(grpc::ServerContext* context) const;

    bool RequiresToken() const { return !internal_token_.empty(); }

private:
    std::string internal_token_;
};
