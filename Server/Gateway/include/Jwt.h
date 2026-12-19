#pragma once

#include <cstdint>
#include <string>

// 网关会话令牌：HS256 JWT。
// 说明：Gateway 是唯一签发方，下游服务通过同一 secret 校验（或由网关注入的 metadata 信任）。
namespace Jwt
{
    struct Claims
    {
        uint64_t steam_id = 0;
        int64_t issued_at = 0;
        int64_t expires_at = 0;
        std::string subject;
    };

    // 签发：payload = {sub, steam_id, iat, exp}
    std::string Sign(uint64_t steam_id, const std::string& secret, int ttl_seconds);

    // 校验签名与过期时间；失败时 error 给出原因（签名错误/格式错误/已过期）
    bool Verify(const std::string& token, const std::string& secret, Claims& claims,
                std::string& error);

    // 供自检/调试使用的分段解析，不校验签名
    bool ParsePayload(const std::string& token, Claims& claims);
} // namespace Jwt
