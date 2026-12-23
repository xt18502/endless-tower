#pragma once

#include <grpcpp/grpcpp.h>

#include <string>

// 8007 内部写接口的调用方校验（UnlockAchievement / UpdateLeaderboard）：
// - 必须携带 x-endless-caller 且属于内部服务白名单；
// - 配置了内部 token 时 x-endless-token 必须一致；
// - 客户端直连（无元数据）一律拒绝，token 为空时 fail closed。
// ValidateSession / SyncCloudSave 是客户端登录与偏好存档入口，不走本校验。
class SteamCallGuard
{
public:
    static constexpr const char* kCallerMetadata = "x-endless-caller";
    static constexpr const char* kTokenMetadata = "x-endless-token";
    static constexpr const char* kRejectedReason = "CALLER_NOT_ALLOWED";

    explicit SteamCallGuard(std::string internal_token);

    bool IsInternalCallAllowed(grpc::ServerContext* context) const;
    std::string CallerName(grpc::ServerContext* context) const;

private:
    std::string internal_token_;
};
