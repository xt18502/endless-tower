#include "SteamTicketValidator.h"

#include "HttpClient.h"
#include "Logger.h"

#include <nlohmann/json.hpp>

#include <cctype>
#include <utility>

namespace gateway
{
    using Json = nlohmann::json;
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

        // Steam 的字段类型并不完全稳定（字符串/数字、bool/0-1），这里做保守解析，
        // 避免类型不符时抛出异常导致网关线程崩溃。
        std::string JsonText(const Json& object, const char* key)
        {
            if (!object.contains(key)) return {};
            const Json& value = object[key];
            if (value.is_string()) return value.get<std::string>();
            if (value.is_number_unsigned()) return std::to_string(value.get<uint64_t>());
            if (value.is_number_integer()) return std::to_string(value.get<int64_t>());
            return {};
        }

        bool JsonFlag(const Json& object, const char* key)
        {
            if (!object.contains(key)) return false;
            const Json& value = object[key];
            if (value.is_boolean()) return value.get<bool>();
            if (value.is_number_integer()) return value.get<int64_t>() != 0;
            if (value.is_string()) return value.get<std::string>() == "true";
            return false;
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

        // GET {base}/ISteamUserAuth/AuthenticateUserTicket/v1/?key=..&appid=..&ticket=..
        std::string url = base_url_;
        if (!url.empty() && url.back() == '/')
        {
            url.pop_back();
        }
        url += "/ISteamUserAuth/AuthenticateUserTicket/v1/?key=" + UrlEncode(web_api_key_) +
               "&appid=" + std::to_string(app_id_) + "&ticket=" + UrlEncode(ticket);

        const long timeout_ms = timeout_ms_ > 0 ? timeout_ms_ : 5000;
        const HttpResult http = HttpGet(url, timeout_ms);
        if (!http.ok)
        {
            result.reason = "Steam Web API 请求失败: " + http.error;
            LOG_ERROR("Steam 票据校验请求失败 app_id={} error={}", app_id_, http.error);
            return result;
        }
        if (http.status_code != 200)
        {
            result.reason = "Steam Web API 返回 HTTP " + std::to_string(http.status_code);
            LOG_ERROR("Steam 票据校验失败 app_id={} http={} body={}", app_id_, http.status_code,
                      http.body.substr(0, 256));
            return result;
        }

        const Json doc = Json::parse(http.body, nullptr, false);
        if (doc.is_discarded())
        {
            result.reason = "Steam Web API 响应不是合法 JSON";
            LOG_ERROR("Steam 票据校验响应解析失败 body={}", http.body.substr(0, 256));
            return result;
        }
        if (doc.contains("error") && doc["error"].is_object())
        {
            const std::string desc = JsonText(doc["error"], "errordesc");
            result.reason = "Steam Web API 错误: " + (desc.empty() ? "未知错误" : desc);
            LOG_ERROR("Steam 票据校验错误响应 body={}", http.body.substr(0, 256));
            return result;
        }

        const Json params = doc.contains("response") && doc["response"].is_object() &&
                                    doc["response"].contains("params")
                                ? doc["response"]["params"]
                                : Json();
        if (!params.is_object())
        {
            result.reason = "Steam Web API 响应缺少 response.params";
            LOG_ERROR("Steam 票据校验响应结构异常 body={}", http.body.substr(0, 256));
            return result;
        }

        const std::string steam_result = JsonText(params, "result");
        if (steam_result != "OK")
        {
            result.reason = "Steam 票据无效: " + (steam_result.empty() ? "缺少 result" : steam_result);
            LOG_WARN("Steam 票据校验未通过 result={}", steam_result);
            return result;
        }

        if (!ParseSteamId(JsonText(params, "steamid"), result.steam_id))
        {
            result.reason = "Steam Web API 返回的 steamid 非法";
            return result;
        }

        const std::string owner_text = JsonText(params, "ownersteamid");
        if (!owner_text.empty())
        {
            uint64_t owner_id = 0;
            if (ParseSteamId(owner_text, owner_id))
            {
                result.owner_steam_id = owner_id;
                if (owner_id != result.steam_id)
                {
                    // 家庭共享：会话仍归属实际登录者，但要留痕便于风控
                    LOG_WARN("Steam 票据来自家庭共享 steam_id={} owner_steamid={}", result.steam_id,
                             owner_id);
                }
            }
        }

        result.vac_banned = JsonFlag(params, "vacbanned");
        result.publisher_banned = JsonFlag(params, "publisherbanned");
        if (result.vac_banned)
        {
            result.reason = "Steam 账号存在 VAC 封禁，拒绝登录";
            LOG_WARN("Steam 票据校验拒绝：VAC 封禁 steam_id={}", result.steam_id);
            return result;
        }
        if (result.publisher_banned)
        {
            result.reason = "Steam 账号存在发行商封禁，拒绝登录";
            LOG_WARN("Steam 票据校验拒绝：发行商封禁 steam_id={}", result.steam_id);
            return result;
        }

        result.ok = true;
        result.reason = "Steam Web API 校验通过";
        LOG_INFO("Steam 票据校验通过 steam_id={} owner_steamid={} vac={}", result.steam_id,
                 result.owner_steam_id, result.vac_banned);
        return result;
    }
} // namespace gateway
