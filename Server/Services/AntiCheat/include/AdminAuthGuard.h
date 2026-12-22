#pragma once

#include <grpcpp/grpcpp.h>

#include <cstdint>
#include <string>
#include <vector>

// 管理面鉴权配置（service_config.json 的 anticheat.admin 节点 + 环境变量）
struct AdminAuthConfig
{
    bool enabled = false;
    std::string token;
    std::vector<std::string> ip_whitelist;
    uint32_t cooldown_max_seconds = 7 * 86400;
    uint32_t idempotency_ttl_days = 90;
};

// 管理面双条件鉴权：x-admin-token + 来源 IP 白名单。
// - 无 token（客户端/其他服务直连）→ INSUFFICIENT_PERMISSIONS(-10)
// - token 缺失/错误 → ADMIN_AUTH_FAILED(-38)
// - IP 未命中白名单 → ADMIN_IP_NOT_ALLOWED(-39)
// - 管理面未启用/未配置 token 或白名单 → SERVICE_UNAVAILABLE(-7)
class AdminAuthGuard
{
public:
    explicit AdminAuthGuard(AdminAuthConfig config);

    int32_t Authorize(grpc::ServerContext* context) const;

    const AdminAuthConfig& Config() const { return config_; }

    static AdminAuthConfig LoadConfig();
    static std::string PeerIp(grpc::ServerContext* context);

private:
    bool IpAllowed(const std::string& ip) const;

    AdminAuthConfig config_;
};
