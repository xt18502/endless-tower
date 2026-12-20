#include "Jwt.h"

#include "Codec.h"
#include "TimeUtil.h"

#include <nlohmann/json.hpp>

#include <vector>

namespace Jwt
{
    namespace
    {
        constexpr const char* kHeader = R"({"alg":"HS256","typ":"JWT"})";

        std::string EncodeSegment(const nlohmann::json& value)
        {
            return Codec::Base64UrlEncode(value.dump());
        }

        std::vector<std::string> Split(const std::string& token)
        {
            std::vector<std::string> parts;
            std::string current;
            for (char c : token)
            {
                if (c == '.')
                {
                    parts.push_back(current);
                    current.clear();
                }
                else
                {
                    current.push_back(c);
                }
            }
            parts.push_back(current);
            return parts;
        }
    } // namespace

    std::string Sign(uint64_t steam_id, const std::string& secret, int ttl_seconds)
    {
        const int64_t now = static_cast<int64_t>(TimeUtil::NowSeconds());
        const int64_t ttl = ttl_seconds > 0 ? ttl_seconds : 7200;

        nlohmann::json payload;
        payload["sub"] = std::to_string(steam_id);
        payload["steam_id"] = steam_id;
        payload["iat"] = now;
        payload["exp"] = now + ttl;

        const std::string header_segment = Codec::Base64UrlEncode(std::string(kHeader));
        const std::string payload_segment = EncodeSegment(payload);
        const std::string signing_input = header_segment + "." + payload_segment;
        const std::string signature = Codec::Base64UrlEncode(Codec::HmacSha256(secret, signing_input));

        return signing_input + "." + signature;
    }

    bool Verify(const std::string& token, const std::string& secret, Claims& claims,
                std::string& error)
    {
        error.clear();
        const std::vector<std::string> parts = Split(token);
        if (parts.size() != 3)
        {
            error = "token 格式错误";
            return false;
        }

        const std::string signing_input = parts[0] + "." + parts[1];
        const std::string expected = Codec::Base64UrlEncode(Codec::HmacSha256(secret, signing_input));
        if (!Codec::ConstantTimeEquals(expected, parts[2]))
        {
            error = "签名校验失败";
            return false;
        }

        std::string header_json;
        if (!Codec::Base64Decode(parts[0], header_json))
        {
            error = "header 解码失败";
            return false;
        }
        try
        {
            const auto header = nlohmann::json::parse(header_json);
            if (header.value("alg", std::string()) != "HS256")
            {
                error = "不支持的 alg";
                return false;
            }
        }
        catch (const std::exception&)
        {
            error = "header 解析失败";
            return false;
        }

        std::string payload_json;
        if (!Codec::Base64Decode(parts[1], payload_json))
        {
            error = "payload 解码失败";
            return false;
        }

        try
        {
            const auto payload = nlohmann::json::parse(payload_json);
            Claims parsed;
            parsed.steam_id = payload.value("steam_id", static_cast<uint64_t>(0));
            parsed.issued_at = payload.value("iat", static_cast<int64_t>(0));
            parsed.expires_at = payload.value("exp", static_cast<int64_t>(0));
            parsed.subject = payload.value("sub", std::string());

            if (parsed.steam_id == 0)
            {
                error = "token 缺少 steam_id";
                return false;
            }
            if (parsed.expires_at <= static_cast<int64_t>(TimeUtil::NowSeconds()))
            {
                error = "token 已过期";
                return false;
            }
            claims = parsed;
            return true;
        }
        catch (const std::exception&)
        {
            error = "payload 解析失败";
            return false;
        }
    }

    bool ParsePayload(const std::string& token, Claims& claims)
    {
        const std::vector<std::string> parts = Split(token);
        if (parts.size() != 3) return false;
        std::string payload_json;
        if (!Codec::Base64Decode(parts[1], payload_json)) return false;
        try
        {
            const auto payload = nlohmann::json::parse(payload_json);
            claims.steam_id = payload.value("steam_id", static_cast<uint64_t>(0));
            claims.issued_at = payload.value("iat", static_cast<int64_t>(0));
            claims.expires_at = payload.value("exp", static_cast<int64_t>(0));
            claims.subject = payload.value("sub", std::string());
            return claims.steam_id != 0;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }
} // namespace Jwt
