#pragma once

#include <string>

// 服务端调用外部 HTTP API 的最小封装（libcurl）。
// 目前只用于 Steam Web API 的 AuthenticateUserTicket 校验；不做连接池/重试，
// 超时与错误全部显式返回，调用方必须把失败当成“校验失败”，不得放行。
namespace gateway
{
    struct HttpResult
    {
        bool ok = false;          // 传输层成功（能拿到 HTTP 响应）
        long status_code = 0;     // HTTP 状态码
        std::string body;         // 响应体
        std::string error;        // 传输层错误：超时、DNS、连接失败等
    };

    // 发起 GET 请求；timeout_ms <= 0 时使用 5000ms
    HttpResult HttpGet(const std::string& url, long timeout_ms);

    // URL 参数编码（curl_easy_escape）
    std::string UrlEncode(const std::string& value);
} // namespace gateway
