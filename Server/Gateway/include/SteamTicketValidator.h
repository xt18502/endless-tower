#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

// Steam 票据校验的接口隔离层。
//
// 开发期使用 MockTicketValidator，接受 "mock:<steam_id>" / "dev:<steam_id>" 形式的票据；
// 生产使用 SteamWebApiTicketValidator，通过 HTTPS 调用
// https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/
// （GET，参数 key/appid/ticket），解析 response.params 里的
// result/steamid/ownersteamid/vacbanned/publisherbanned。
// 缺少 appid/key、HTTP 失败、超时、result != OK、VAC/发行商封禁一律返回失败，
// 绝不静默放行；只有配置了 key 时才会发起网络请求。
// 测试时可用 steam.web_api_base / ENDLESS_TOWER_STEAM_WEB_API_BASE 指向本地假服务。

namespace gateway
{
    struct TicketValidationResult
    {
        bool ok = false;
        uint64_t steam_id = 0;
        uint64_t owner_steam_id = 0;  // 家庭共享拥有者（与 steam_id 不同表示共享）
        bool vac_banned = false;
        bool publisher_banned = false;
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

    // 生产票据：Steam Web API 服务端校验
    class SteamWebApiTicketValidator final : public ISteamTicketValidator
    {
    public:
        SteamWebApiTicketValidator(std::string web_api_key, uint32_t app_id,
                                   std::string base_url = "https://api.steampowered.com",
                                   long timeout_ms = 5000)
            : web_api_key_(std::move(web_api_key)),
              app_id_(app_id),
              base_url_(std::move(base_url)),
              timeout_ms_(timeout_ms)
        {
        }

        std::string Name() const override { return "steam_web_api"; }
        TicketValidationResult Validate(const std::string& ticket) override;

        bool IsConfigured() const { return !web_api_key_.empty() && app_id_ != 0; }

    private:
        std::string web_api_key_;
        uint32_t app_id_ = 0;
        std::string base_url_;
        long timeout_ms_ = 5000;
    };

    // 判断票据是否属于开发期 mock 格式
    bool IsMockTicket(const std::string& ticket);
} // namespace gateway
