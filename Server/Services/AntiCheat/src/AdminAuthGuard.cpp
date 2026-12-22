#include "AdminAuthGuard.h"

#include "ConfigManager.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <arpa/inet.h>

#include <cstdlib>
#include <cstring>

namespace
{
constexpr const char* kTokenMetadata = "x-admin-token";

bool ParseIpv4(const std::string& ip, uint32_t* out)
{
    in_addr address{};
    if (inet_pton(AF_INET, ip.c_str(), &address) != 1)
    {
        return false;
    }
    *out = ntohl(address.s_addr);
    return true;
}

bool Ipv4InCidr(const std::string& ip, const std::string& cidr)
{
    const auto slash = cidr.find('/');
    if (slash == std::string::npos)
    {
        return false;
    }
    uint32_t network = 0;
    uint32_t address = 0;
    if (!ParseIpv4(cidr.substr(0, slash), &network) || !ParseIpv4(ip, &address))
    {
        return false;
    }
    const int bits = std::atoi(cidr.substr(slash + 1).c_str());
    if (bits < 0 || bits > 32)
    {
        return false;
    }
    const uint32_t mask = bits == 0 ? 0u : (0xFFFFFFFFu << (32 - bits));
    return (address & mask) == (network & mask);
}

std::string EnvOrEmpty(const char* name)
{
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
}
}

AdminAuthGuard::AdminAuthGuard(AdminAuthConfig config) : config_(std::move(config))
{
}

int32_t AdminAuthGuard::Authorize(grpc::ServerContext* context) const
{
    if (!config_.enabled || config_.token.empty() || config_.ip_whitelist.empty())
    {
        LOG_ERROR("Admin plane disabled: enabled={} token_configured={} whitelist={}",
                  config_.enabled, !config_.token.empty(), config_.ip_whitelist.size());
        return ErrorCode::SERVICE_UNAVAILABLE;
    }
    if (context == nullptr)
    {
        return ErrorCode::INSUFFICIENT_PERMISSIONS;
    }

    const auto& metadata = context->client_metadata();
    const auto it = metadata.find(kTokenMetadata);
    if (it == metadata.end())
    {
        // 非管理面调用方（客户端/DS/其他服务）：不暴露管理面存在
        return ErrorCode::INSUFFICIENT_PERMISSIONS;
    }
    const std::string token(it->second.data(), it->second.size());
    if (token != config_.token)
    {
        return ErrorCode::ADMIN_AUTH_FAILED;
    }

    if (!IpAllowed(PeerIp(context)))
    {
        return ErrorCode::ADMIN_IP_NOT_ALLOWED;
    }
    return ErrorCode::SUCCESS;
}

std::string AdminAuthGuard::PeerIp(grpc::ServerContext* context)
{
    if (context == nullptr)
    {
        return {};
    }
    const std::string peer = context->peer();
    if (peer.rfind("ipv4:", 0) == 0)
    {
        const std::string rest = peer.substr(5);
        const auto colon = rest.rfind(':');
        return colon == std::string::npos ? rest : rest.substr(0, colon);
    }
    if (peer.rfind("ipv6:", 0) == 0)
    {
        const auto open = peer.find('[');
        const auto close = peer.find(']');
        if (open != std::string::npos && close != std::string::npos && close > open)
        {
            return peer.substr(open + 1, close - open - 1);
        }
        return peer.substr(5);
    }
    return {};
}

bool AdminAuthGuard::IpAllowed(const std::string& ip) const
{
    if (ip.empty())
    {
        return false;
    }
    for (const auto& entry : config_.ip_whitelist)
    {
        if (entry == ip)
        {
            return true;
        }
        if (entry.find('/') != std::string::npos && Ipv4InCidr(ip, entry))
        {
            return true;
        }
    }
    return false;
}

AdminAuthConfig AdminAuthGuard::LoadConfig()
{
    AdminAuthConfig config;
    const Json& root = ConfigManager::Instance().GetRoot();
    if (root.contains("anticheat") && root["anticheat"].contains("admin"))
    {
        const Json& admin = root["anticheat"]["admin"];
        config.enabled = admin.value("enabled", false);
        if (admin.contains("ip_whitelist") && admin["ip_whitelist"].is_array())
        {
            for (const auto& item : admin["ip_whitelist"])
            {
                if (item.is_string())
                {
                    config.ip_whitelist.push_back(item.get<std::string>());
                }
            }
        }
        config.cooldown_max_seconds = admin.value("cooldown_max_seconds", 7 * 86400);
        config.idempotency_ttl_days = admin.value("idempotency_ttl_days", 90);
    }

    // token 只从环境变量注入，不落配置文件与日志
    config.token = EnvOrEmpty("ENDLESS_TOWER_ADMIN_TOKEN");
    const std::string enabled_env = EnvOrEmpty("ENDLESS_TOWER_ADMIN_ENABLED");
    if (!enabled_env.empty())
    {
        config.enabled = enabled_env == "1" || enabled_env == "true" || enabled_env == "TRUE";
    }
    return config;
}
