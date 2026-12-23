#include "CosmeticCallGuard.h"

#include <algorithm>
#include <array>

namespace
{
// 8006 写接口只允许内部编排与 Steam 回调；客户端直连不在白名单内
const std::array<const char*, 3> kAllowedCallers = {
    "TowerClimbService",
    "SteamService",
    "AdminTool",
};
}

CosmeticCallGuard::CosmeticCallGuard(std::string internal_token)
    : internal_token_(std::move(internal_token))
{
}

std::string CosmeticCallGuard::CallerName(grpc::ServerContext* context) const
{
    if (context == nullptr)
    {
        return {};
    }

    const auto& metadata = context->client_metadata();
    auto it = metadata.find(kCallerMetadata);
    if (it == metadata.end())
    {
        return {};
    }
    return std::string(it->second.data(), it->second.size());
}

bool CosmeticCallGuard::IsAllowedCall(grpc::ServerContext* context) const
{
    const std::string caller = CallerName(context);
    if (caller.empty())
    {
        return false;
    }

    const bool allowed_caller = std::any_of(
        kAllowedCallers.begin(), kAllowedCallers.end(),
        [&caller](const char* name) { return caller == name; });
    if (!allowed_caller)
    {
        return false;
    }

    if (internal_token_.empty())
    {
        // 未配置内部令牌时 fail closed：写接口一律拒绝，不能只凭可伪造的 x-endless-caller 放行
        return false;
    }

    if (context == nullptr)
    {
        return false;
    }
    const auto& metadata = context->client_metadata();
    auto it = metadata.find(kTokenMetadata);
    if (it == metadata.end())
    {
        return false;
    }

    const std::string token(it->second.data(), it->second.size());
    return token == internal_token_;
}
