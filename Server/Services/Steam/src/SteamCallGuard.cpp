#include "SteamCallGuard.h"

#include <algorithm>
#include <array>

namespace
{
// 8007 的成就解锁与 Steam 榜同步由内部编排服务发起；客户端直连不在白名单内
const std::array<const char*, 4> kAllowedCallers = {
    "TowerClimbService",
    "CharacterGrowthService",
    "SeasonService",
    "AdminTool",
};
}

SteamCallGuard::SteamCallGuard(std::string internal_token)
    : internal_token_(std::move(internal_token))
{
}

std::string SteamCallGuard::CallerName(grpc::ServerContext* context) const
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

bool SteamCallGuard::IsInternalCallAllowed(grpc::ServerContext* context) const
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
        // 未配置内部令牌时 fail closed：不能只凭可伪造的 x-endless-caller 放行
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
