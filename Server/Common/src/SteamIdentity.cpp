#include "SteamIdentity.h"

#include "Codec.h"
#include "ConfigManager.h"
#include "Logger.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace
{
    constexpr const char* kSteamIdMetadata = "x-steam-id";
    constexpr const char* kServiceTokenMetadata = "x-service-token";

    std::string MetadataValue(const std::multimap<grpc::string_ref, grpc::string_ref>& metadata,
                              const char* key)
    {
        const auto it = metadata.find(key);
        if (it == metadata.end())
        {
            return std::string();
        }
        return std::string(it->second.data(), it->second.size());
    }

    // 严格解析：只接受纯数字，避免 "+1"、" 1"、"1abc" 之类的绕过
    bool ParseSteamId(const std::string& text, uint64_t& out)
    {
        if (text.empty() || text.size() > 20)
        {
            return false;
        }
        for (char c : text)
        {
            if (c < '0' || c > '9')
            {
                return false;
            }
        }
        errno = 0;
        char* end = nullptr;
        const unsigned long long value = std::strtoull(text.c_str(), &end, 10);
        if (errno != 0 || end == nullptr || *end != '\0')
        {
            return false;
        }
        out = static_cast<uint64_t>(value);
        return true;
    }

    bool IsExemptMethod(const std::string& method)
    {
        // 健康检查与反射不带玩家身份，必须放行，否则 k8s/探活全部失败
        return method.rfind("/grpc.health.v1.", 0) == 0 || method.rfind("/grpc.reflection.", 0) == 0;
    }

    // 返回空串表示校验通过，否则是拒绝原因（同时给出 grpc 状态码）
    grpc::Status CheckMetadata(const std::multimap<grpc::string_ref, grpc::string_ref>& metadata)
    {
        const std::string token = MetadataValue(metadata, kServiceTokenMetadata);
        const std::string steam_id_text = MetadataValue(metadata, kSteamIdMetadata);
        const std::string& expected_token = SteamIdentity::ServiceToken();

        const bool token_present = !token.empty();
        const bool token_valid = token_present && !expected_token.empty() &&
                                 Codec::ConstantTimeEquals(token, expected_token);

        if (token_present && !token_valid)
        {
            // 伪造/过期的服务令牌直接拒绝，不能退回玩家身份继续尝试
            LOG_WARN("服务令牌校验失败，拒绝调用");
            return grpc::Status(grpc::StatusCode::PERMISSION_DENIED, "服务令牌无效");
        }

        if (steam_id_text.empty())
        {
            if (token_valid)
            {
                // 内部广播类调用可以不带玩家身份，具体 handler 再按需校验 steam_id
                return grpc::Status::OK;
            }
            LOG_WARN("缺少 x-steam-id，拒绝调用");
            return grpc::Status(grpc::StatusCode::UNAUTHENTICATED, "缺少 x-steam-id 身份元数据");
        }

        uint64_t steam_id = 0;
        if (!ParseSteamId(steam_id_text, steam_id) || steam_id == 0)
        {
            LOG_WARN("x-steam-id 非法: {}", steam_id_text);
            return grpc::Status(grpc::StatusCode::PERMISSION_DENIED, "x-steam-id 非法");
        }

        return grpc::Status::OK;
    }

    class IdentityInterceptor final : public grpc::experimental::Interceptor
    {
    public:
        explicit IdentityInterceptor(grpc::experimental::ServerRpcInfo* info) : info_(info) {}

        void Intercept(grpc::experimental::InterceptorBatchMethods* methods) override
        {
            if (methods->QueryInterceptionHookPoint(
                    grpc::experimental::InterceptionHookPoints::POST_RECV_INITIAL_METADATA))
            {
                const std::string method = info_ != nullptr ? info_->method() : std::string();
                if (!IsExemptMethod(method))
                {
                    auto* metadata = methods->GetRecvInitialMetadata();
                    if (metadata != nullptr)
                    {
                        rejection_ = CheckMetadata(*metadata);
                        if (!rejection_.ok())
                        {
                            LOG_WARN("拒绝调用 {}：{}", method, rejection_.error_message());
                        }
                    }
                }
            }

            // gRPC C++ 的服务端拦截器不能阻止 handler 执行，这里在回包前覆盖状态码，
            // 保证客户端一定拿到 UNAUTHENTICATED/PERMISSION_DENIED；
            // 请求体与 metadata 的一致性由 handler 内的 SteamIdentity::VerifySteamId 强制校验。
            if (methods->QueryInterceptionHookPoint(
                    grpc::experimental::InterceptionHookPoints::PRE_SEND_STATUS) &&
                !rejection_.ok())
            {
                methods->ModifySendStatus(rejection_);
            }

            methods->Proceed();
        }

    private:
        grpc::experimental::ServerRpcInfo* info_ = nullptr;
        grpc::Status rejection_ = grpc::Status::OK;
    };

    class IdentityInterceptorFactory final : public grpc::experimental::ServerInterceptorFactoryInterface
    {
    public:
        grpc::experimental::Interceptor* CreateServerInterceptor(
            grpc::experimental::ServerRpcInfo* info) override
        {
            return new IdentityInterceptor(info);
        }
    };
} // namespace

const std::string& SteamIdentity::ServiceToken()
{
    static const std::string token = [] {
        std::string value;
        if (const char* env = std::getenv("ENDLESS_TOWER_SERVICE_TOKEN"); env != nullptr && *env != '\0')
        {
            value = env;
        }
        else
        {
            value = ConfigManager::Instance().GetString("security", "internal_service_token", "");
        }

        if (value.empty())
        {
            LOG_WARN("security.internal_service_token 未配置且未设置 ENDLESS_TOWER_SERVICE_TOKEN，"
                     "服务间内部接口将全部拒绝");
        }
        else if (value == "dev-only-change-me")
        {
            LOG_WARN("内部服务令牌仍是开发默认值，上线前必须用 ENDLESS_TOWER_SERVICE_TOKEN 覆盖");
        }
        return value;
    }();
    return token;
}

void SteamIdentity::ApplyInternalMetadata(grpc::ClientContext& context, uint64_t steam_id)
{
    context.AddMetadata(kSteamIdMetadata, std::to_string(steam_id));
    const std::string& token = ServiceToken();
    if (!token.empty())
    {
        context.AddMetadata(kServiceTokenMetadata, token);
    }
    context.AddMetadata("x-request-id", Codec::RandomHex(8, "svc-"));
}

bool SteamIdentity::IsInternalCall(grpc::ServerContext* context)
{
    if (context == nullptr)
    {
        return false;
    }
    const auto& metadata = context->client_metadata();
    const auto it = metadata.find(kServiceTokenMetadata);
    if (it == metadata.end())
    {
        return false;
    }
    const std::string provided(it->second.data(), it->second.size());
    const std::string& expected = ServiceToken();
    return !provided.empty() && !expected.empty() && Codec::ConstantTimeEquals(provided, expected);
}

uint64_t SteamIdentity::MetadataSteamId(grpc::ServerContext* context)
{
    if (context == nullptr)
    {
        return 0;
    }
    const auto& metadata = context->client_metadata();
    const auto it = metadata.find(kSteamIdMetadata);
    if (it == metadata.end())
    {
        return 0;
    }
    uint64_t steam_id = 0;
    if (!ParseSteamId(std::string(it->second.data(), it->second.size()), steam_id))
    {
        return 0;
    }
    return steam_id;
}

grpc::Status SteamIdentity::VerifySteamId(grpc::ServerContext* context, uint64_t body_steam_id)
{
    if (body_steam_id == 0)
    {
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, "steam_id 不能为 0");
    }

    const uint64_t identity = MetadataSteamId(context);
    if (identity == 0)
    {
        LOG_WARN("请求体 steam_id={} 但缺少可信的 x-steam-id 身份", body_steam_id);
        return grpc::Status(grpc::StatusCode::PERMISSION_DENIED, "缺少可信的 x-steam-id 身份元数据");
    }

    // 内部调用与玩家调用使用同一条规则：请求体不得冒充他人
    if (identity != body_steam_id)
    {
        LOG_WARN("越权请求：metadata steam_id={} 与请求体 steam_id={} 不一致", identity, body_steam_id);
        return grpc::Status(grpc::StatusCode::PERMISSION_DENIED, "请求 steam_id 与登录身份不一致");
    }

    return grpc::Status::OK;
}

grpc::Status SteamIdentity::RequireInternal(grpc::ServerContext* context)
{
    if (!IsInternalCall(context))
    {
        LOG_WARN("非内部调用尝试访问赛季编排/重置接口，已拒绝");
        return grpc::Status(grpc::StatusCode::PERMISSION_DENIED, "该接口仅限服务间内部调用");
    }
    return grpc::Status::OK;
}

std::unique_ptr<grpc::experimental::ServerInterceptorFactoryInterface>
SteamIdentity::CreateInterceptorFactory()
{
    return std::make_unique<IdentityInterceptorFactory>();
}
