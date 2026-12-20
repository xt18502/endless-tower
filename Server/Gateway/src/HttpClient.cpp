#include "HttpClient.h"

#include "Logger.h"

#include <curl/curl.h>

#include <mutex>

namespace gateway
{
    namespace
    {
        std::once_flag g_curl_init_once;

        void EnsureCurlInitialized()
        {
            std::call_once(g_curl_init_once, []() {
                const CURLcode code = curl_global_init(CURL_GLOBAL_DEFAULT);
                if (code != CURLE_OK)
                {
                    LOG_ERROR("libcurl 全局初始化失败: {}", curl_easy_strerror(code));
                }
            });
        }

        std::size_t WriteBody(char* data, std::size_t size, std::size_t count, void* userdata)
        {
            const std::size_t total = size * count;
            static_cast<std::string*>(userdata)->append(data, total);
            return total;
        }
    } // namespace

    std::string UrlEncode(const std::string& value)
    {
        EnsureCurlInitialized();
        CURL* handle = curl_easy_init();
        if (handle == nullptr)
        {
            return value;
        }
        char* escaped = curl_easy_escape(handle, value.c_str(), static_cast<int>(value.size()));
        std::string result = escaped != nullptr ? escaped : value;
        if (escaped != nullptr)
        {
            curl_free(escaped);
        }
        curl_easy_cleanup(handle);
        return result;
    }

    HttpResult HttpGet(const std::string& url, long timeout_ms)
    {
        EnsureCurlInitialized();

        HttpResult result;
        CURL* handle = curl_easy_init();
        if (handle == nullptr)
        {
            result.error = "curl_easy_init 失败";
            return result;
        }

        const long effective_timeout = timeout_ms > 0 ? timeout_ms : 5000;
        curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
        curl_easy_setopt(handle, CURLOPT_HTTPGET, 1L);
        curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, effective_timeout);
        curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, effective_timeout);
        curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(handle, CURLOPT_USERAGENT, "EndlessTowerServer/1.0");
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, WriteBody);
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, &result.body);
        // TLS 证书使用系统 CA；Steam 为公网 HTTPS，不能关闭校验
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);

        const CURLcode code = curl_easy_perform(handle);
        if (code == CURLE_OK)
        {
            curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &result.status_code);
            result.ok = true;
        }
        else
        {
            result.error = curl_easy_strerror(code);
            if (code == CURLE_OPERATION_TIMEDOUT)
            {
                result.error = "请求超时（" + std::to_string(effective_timeout) + "ms）";
            }
        }

        curl_easy_cleanup(handle);
        return result;
    }
} // namespace gateway
