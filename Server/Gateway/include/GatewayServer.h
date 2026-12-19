#pragma once

#include "NetCompat.h"
#include "SteamTicketValidator.h"
#include "WebSocketCodec.h"

#include <grpcpp/generic/generic_stub.h>
#include <grpcpp/grpcpp.h>
// gRPC 1.30（Ubuntu 22.04）的 grpcpp.h 不会间接包含 ClientAsyncResponseReader，
// 需要显式包含；1.51 该头文件仍在（转发到官方声明）。
#include <grpcpp/support/async_unary_call.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace gateway
{
    // 网关自身错误码（与业务错误码 4xxx 分开，避免混淆）
    namespace GatewayError
    {
        constexpr int32_t BAD_REQUEST = 40000;
        constexpr int32_t UNAUTHORIZED = 40100;
        constexpr int32_t FORBIDDEN = 40300;
        constexpr int32_t NOT_FOUND = 40400;
        constexpr int32_t REPLAY_DETECTED = 40900;
        constexpr int32_t RATE_LIMITED = 42900;
        constexpr int32_t UPSTREAM_ERROR = 50200;
        constexpr int32_t SERVICE_UNAVAILABLE = 50300;
    } // namespace GatewayError

    struct GatewayOptions
    {
        std::string listen_host = "0.0.0.0";
        uint16_t listen_port = 8000;

        // 会话令牌
        std::string jwt_secret;
        int token_ttl_seconds = 7200;

        // 限流与防重放（按连接计）
        int rate_limit_per_second = 30;
        int rate_limit_burst = 60;
        int replay_window_seconds = 300;

        // 转发
        int rpc_timeout_ms = 5000;

        // 票据校验
        bool allow_mock_ticket = true;
        uint32_t steam_app_id = 0;
        std::string steam_web_api_key;
        std::string steam_web_api_base = "https://api.steampowered.com";
        int steam_web_api_timeout_ms = 5000;

        // 服务名 -> host:port
        std::unordered_map<std::string, std::string> services;
    };

    class GatewayServer
    {
    public:
        explicit GatewayServer(GatewayOptions options);
        ~GatewayServer();

        bool Start(std::string& error);
        void Stop();

        bool Running() const { return running_.load(); }

    private:
        struct SessionState
        {
            uint64_t steam_id = 0;
            std::string token;
            int64_t expires_at = 0;

            // 令牌桶（单连接单线程，无需加锁）
            double tokens = 0.0;
            std::chrono::steady_clock::time_point last_refill;
        };

        struct Upstream
        {
            std::shared_ptr<grpc::Channel> channel;
            std::shared_ptr<grpc::GenericStub> stub;
        };

        // gRPC 1.51 的 GenericStub 只提供异步/回调接口，这里用一个共享 CompletionQueue
        // 把异步 unary 调用包装成同步调用，连接线程（每连接一个线程）直接阻塞等待结果。
        struct CompletionTag
        {
            virtual ~CompletionTag() = default;
            virtual void Proceed(bool ok) = 0;
        };

        struct UnaryCallState final : CompletionTag
        {
            grpc::ClientContext context;
            grpc::ByteBuffer request;
            grpc::ByteBuffer response;
            grpc::Status status;
            std::unique_ptr<grpc::ClientAsyncResponseReader<grpc::ByteBuffer>> reader;

            std::mutex mutex;
            std::condition_variable cv;
            bool done = false;

            void Proceed(bool /*ok*/) override
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    done = true;
                }
                cv.notify_all();
            }
        };

        void CompletionLoop();

        void AcceptLoop();
        void ServeConnection(SocketHandle sock);

        // 返回 false 表示连接已终止
        bool HandleMessage(websocket::Connection& ws, SessionState& session,
                           const std::string& text);

        void HandleAuth(websocket::Connection& ws, SessionState& session,
                        const std::string& ticket, const std::string& request_id);
        void HandleCall(websocket::Connection& ws, SessionState& session, const std::string& body);
        void HandleHealthz(SocketHandle sock);
        void HandlePlainHttp(SocketHandle sock, const websocket::HttpRequest& request);

        bool ConsumeRateToken(SessionState& session);
        bool MarkRequestOnce(uint64_t steam_id, const std::string& request_id, std::string& error);

        std::shared_ptr<Upstream> ResolveUpstream(const std::string& service, std::string& target);

        void SendError(websocket::Connection& ws, const std::string& request_id, int32_t code,
                       const std::string& message);
        void SendJson(websocket::Connection& ws, const std::string& payload);

        GatewayOptions options_;
        std::unique_ptr<ISteamTicketValidator> mock_validator_;
        std::unique_ptr<SteamWebApiTicketValidator> web_api_validator_;

        std::atomic<bool> running_{false};
        SocketHandle listen_sock_ = kInvalidSocket;
        std::thread accept_thread_;
        std::vector<std::thread> connection_threads_;
        std::mutex clients_mutex_;
        std::set<SocketHandle> clients_;

        std::mutex upstream_mutex_;
        std::unordered_map<std::string, std::shared_ptr<Upstream>> upstreams_;

        std::unique_ptr<grpc::CompletionQueue> completion_queue_;
        std::thread completion_thread_;

        // 防重放：Redis SETNX 优先，Redis 不可用时退回进程内带过期的集合
        std::mutex replay_mutex_;
        std::unordered_map<std::string, int64_t> replay_seen_;
        std::atomic<bool> redis_available_{false};

        std::chrono::steady_clock::time_point started_at_;
    };
} // namespace gateway
