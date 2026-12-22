#include "ItemCallGuard.h"

#include <algorithm>
#include <array>

namespace
{
const std::array<const char*, 8> kAllowedCallers = {
    "CharacterGrowthService",
    "SkillSystemService",
    "TowerClimbService",
    "SeasonService",
    "TradingService",
    "SteamService",
    "AntiCheatService",
    "AdminTool",
};
}

ItemCallGuard::ItemCallGuard(std::string internal_token)
    : internal_token_(std::move(internal_token))
{
}

std::string ItemCallGuard::CallerName(grpc::ServerContext* context) const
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

bool ItemCallGuard::IsInternalCall(grpc::ServerContext* context) const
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
        // 未配置 token（开发环境）：仅校验调用方名称，生产环境必须配置
        return true;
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
