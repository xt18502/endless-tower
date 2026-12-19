#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

// Steam 票据校验的接口隔离层。
//
// 现状：仓库内没有 Steamworks SDK（Client/Plugins 下只有占位），服务端也没有接入
// Steam Web API 的 HTTP 客户端，因此生产校验无法真正发起网络调用。这里用接口把
// “校验”与“会话签发”解耦：
//   - 开发期使用 MockTicketValidator，接受 "mock:<steam_id>" / "dev:<steam_id>" 形式的票据；
//   - 生产使用 SteamWebApiTicketValidator，接口已就位，缺少 appid/key/HTTP 客户端时
//     明确返回“未接入”，绝不静默放行。
// 接入真实校验时只需在 SteamWebApiTicketValidator::Validate 里补一次
// https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/ 调用（GET/POST 均可），
// 解析 response.params.steamid 与 response.params.ownersteamid 即可，调用方代码不用改。

namespace gateway
{
    struct TicketValidationResult
    {
        bool ok = false;
        uint64_t steam_id = 0;
        std::string validator;   // 实际使用的校验器名称，写入日志与响应便于排障
        std::string reason;      // 失败原因
    };

    class ISteamTicketValidator
    {
    public:
        virtual ~ISteamTicketValidator() = default;
        virtual std::string Name() const = 0;
        virtual TicketValidationResult Validate(const std::string& ticket) = 0;
    };

    // 开发期票据："mock:7656119..." 或 "dev:7656119..."，steam_id 必须是纯数字
    class MockTicketValidator final : public ISteamTicketValidator
    {
    public:
        std::string Name() const override { return "mock"; }
        TicketValidationResult Validate(const std::string& ticket) override;
    };

    // 生产票据：Steam Web API 服务端校验（当前为未接入占位）
    class SteamWebApiTicketValidator final : public ISteamTicketValidator
    {
    public:
        explicit SteamWebApiTicketValidator(std::string web_api_key, uint32_t app_id)
            : web_api_key_(std::move(web_api_key)), app_id_(app_id)
        {
        }

        std::string Name() const override { return "steam_web_api"; }
        TicketValidationResult Validate(const std::string& ticket) override;

        bool IsConfigured() const { return !web_api_key_.empty() && app_id_ != 0; }

    private:
        std::string web_api_key_;
        uint32_t app_id_ = 0;
    };

    // 判断票据是否属于开发期 mock 格式
    bool IsMockTicket(const std::string& ticket);
} // namespace gateway
