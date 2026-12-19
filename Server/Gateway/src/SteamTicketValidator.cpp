#include "SteamTicketValidator.h"

#include "Logger.h"

#include <cctype>
#include <utility>

namespace gateway
{
    namespace
    {
        bool ParseSteamId(const std::string& text, uint64_t& steam_id)
        {
            if (text.empty() || text.size() > 20) return false;
            uint64_t value = 0;
            for (char c : text)
            {
                if (!std::isdigit(static_cast<unsigned char>(c))) return false;
                value = value * 10 + static_cast<uint64_t>(c - '0');
            }
            if (value == 0) return false;
            steam_id = value;
            return true;
        }
    } // namespace

    bool IsMockTicket(const std::string& ticket)
    {
        return ticket.rfind("mock:", 0) == 0 || ticket.rfind("dev:", 0) == 0;
    }

    TicketValidationResult MockTicketValidator::Validate(const std::string& ticket)
    {
        TicketValidationResult result;
        result.validator = Name();

        const std::size_t separator = ticket.find(':');
        if (separator == std::string::npos)
        {
            result.reason = "开发期票据格式应为 mock:<steam_id>";
            return result;
        }

        const std::string prefix = ticket.substr(0, separator);
        if (prefix != "mock" && prefix != "dev")
        {
            result.reason = "开发期票据前缀非法";
            return result;
        }

        if (!ParseSteamId(ticket.substr(separator + 1), result.steam_id))
        {
            result.reason = "票据中的 steam_id 不是合法数字";
            return result;
        }

        result.ok = true;
        result.reason = "开发期 mock 校验通过（未连接 Steam）";
        LOG_WARN("使用开发期 mock 票据登录 steam_id={}，生产环境必须关闭 gateway.allow_mock_ticket",
                 result.steam_id);
        return result;
    }

    TicketValidationResult SteamWebApiTicketValidator::Validate(const std::string& ticket)
    {
        TicketValidationResult result;
        result.validator = Name();

        if (ticket.empty())
        {
            result.reason = "票据为空";
            return result;
        }

        if (!IsConfigured())
        {
            result.reason = "Steam Web API 未配置 appid/api_key，拒绝放行";
            LOG_ERROR("Steam 票据校验未接入：缺少 appid 或 web_api_key");
            return result;
        }

        // TODO(真实接入)：用 HTTPS 调用 Steam Web API 完成服务端校验：
        //   GET https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/
        //       ?key=<web_api_key>&appid=<app_id>&ticket=<hex ticket>
        //   成功条件：response.params.result == "OK" 且 response.params.publisherbanned == false，
        //   取 response.params.steamid 作为会话玩家；ownersteamid 与 steamid 不同说明是家庭共享，
        //   按项目策略决定是否拒绝。
        // 当前仓库没有 HTTP 客户端依赖，这里返回明确失败，避免出现“假装校验通过”的安全缺口。
        result.reason = "Steam Web API 校验尚未接入（缺少 HTTP 客户端依赖），拒绝放行";
        LOG_ERROR("Steam 票据校验未接入，ticket 长度={}，已拒绝", ticket.size());
        return result;
    }
} // namespace gateway
