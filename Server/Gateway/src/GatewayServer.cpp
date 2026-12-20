#include "GatewayServer.h"

#include "Codec.h"
#include "CommonDef.h"
#include "ConfigManager.h"
#include "Jwt.h"
#include "Logger.h"
#include "RedisPool.h"
#include "TimeUtil.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace gateway
{
    namespace
    {
        constexpr int32_t kCloseNormal = 1000;
        constexpr int32_t kClosePolicyViolation = 1008;

        // 只保留 ASCII 可见字符，避免日志与响应注入
        std::string Sanitize(const std::string& text, size_t limit = 256)
        {
            std::string out;
            out.reserve(std::min(text.size(), limit));
            for (char c : text)
            {
                if (out.size() >= limit) break;
                out.push_back((c >= 0x20 && c < 0x7F) ? c : '?');
            }
            return out;
        }

        int64_t NowSeconds()
        {
            return static_cast<int64_t>(TimeUtil::NowSeconds());
        }

        // 所有 HTTP 响应（含 101）都带这个标记头，便于客户端/curl 区分
        // “请求到底有没有到网关”——若 404 响应里没有它，说明 8000 上回包的不是本网关。
        std::string GatewayMarkerHeaders()
        {
            return "X-EndlessTower-Gateway: Gateway/" + std::to_string(SERVICE_VERSION) + "\r\n";
        }

        // UE 的 FWebSocketsModule 默认请求 "GET / HTTP/1.1"；为兼容显式配置
        // ws://host:8000/ws 的客户端，两条路径都接受，其余路径明确 404。
        bool IsWebSocketPath(std::string path)
        {
            if (path.empty()) return true;
            // 经过显式代理时 request-target 可能是 absolute-form（GET ws://host:8000/ HTTP/1.1），
            // 先取出其中的路径部分再判断，避免把合法握手误判成未知路径。
            const std::size_t scheme = path.find("://");
            if (scheme != std::string::npos)
            {
                const std::size_t slash = path.find('/', scheme + 3);
                path = slash == std::string::npos ? "/" : path.substr(slash);
            }
            while (path.size() > 1 && path.back() == '/')
            {
                path.pop_back();
            }
            return path == "/" || path == "/ws";
        }
    } // namespace

    GatewayServer::GatewayServer(GatewayOptions options) : options_(std::move(options))
    {
        if (options_.allow_mock_ticket)
        {
            mock_validator_ = std::make_unique<MockTicketValidator>();
        }
        web_api_validator_ = std::make_unique<SteamWebApiTicketValidator>(
            options_.steam_web_api_key, options_.steam_app_id, options_.steam_web_api_base,
            static_cast<long>(options_.steam_web_api_timeout_ms));
    }

    GatewayServer::~GatewayServer()
    {
        Stop();
    }

    bool GatewayServer::Start(std::string& error)
    {
        error.clear();

        if (!net::Startup())
        {
            error = "网络子系统初始化失败";
            return false;
        }

        if (options_.jwt_secret.empty())
        {
            error = "gateway.jwt_secret 未配置";
            return false;
        }

        listen_sock_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listen_sock_ == kInvalidSocket)
        {
            error = "创建监听 socket 失败";
            return false;
        }

        int reuse = 1;
        setsockopt(listen_sock_, SOL_SOCKET, SO_REUSEADDR,
                   reinterpret_cast<const char*>(&reuse), sizeof(reuse));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(options_.listen_port);
        addr.sin_addr.s_addr = options_.listen_host == "0.0.0.0"
                                   ? INADDR_ANY
                                   : inet_addr(options_.listen_host.c_str());

        if (::bind(listen_sock_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
            ::listen(listen_sock_, 64) != 0)
        {
            error = "绑定 " + options_.listen_host + ":" + std::to_string(options_.listen_port) + " 失败";
            net::Close(listen_sock_);
            listen_sock_ = kInvalidSocket;
            return false;
        }

        redis_available_ = RedisPool::Instance().IsInitialized();
        if (!redis_available_)
        {
            LOG_WARN("Redis 不可用，防重放退化为进程内集合（多实例部署时需恢复 Redis）");
        }

        started_at_ = std::chrono::steady_clock::now();
        completion_queue_ = std::make_unique<grpc::CompletionQueue>();
        completion_thread_ = std::thread(&GatewayServer::CompletionLoop, this);
        running_ = true;
        accept_thread_ = std::thread(&GatewayServer::AcceptLoop, this);

        LOG_INFO("Gateway 接入层已启动: {}:{}（WebSocket + JWT + gRPC 转发），下游 {} 个服务",
                 options_.listen_host, options_.listen_port, options_.services.size());
        return true;
    }

    void GatewayServer::Stop()
    {
        if (!running_.exchange(false))
        {
            return;
        }

        if (listen_sock_ != kInvalidSocket)
        {
            net::Shutdown(listen_sock_);
        }
        if (accept_thread_.joinable())
        {
            accept_thread_.join();
        }
        if (listen_sock_ != kInvalidSocket)
        {
            net::Close(listen_sock_);
            listen_sock_ = kInvalidSocket;
        }

        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            for (SocketHandle client : clients_)
            {
                net::Shutdown(client);
            }
        }

        for (auto& thread : connection_threads_)
        {
            if (thread.joinable())
            {
                thread.join();
            }
        }
        connection_threads_.clear();

        if (completion_queue_)
        {
            completion_queue_->Shutdown();
        }
        if (completion_thread_.joinable())
        {
            completion_thread_.join();
        }
        completion_queue_.reset();

        net::Cleanup();
        LOG_INFO("Gateway 接入层已停止");
    }

    void GatewayServer::CompletionLoop()
    {
        void* tag = nullptr;
        bool ok = false;
        while (completion_queue_->Next(&tag, &ok))
        {
            if (tag == nullptr) continue;
            static_cast<CompletionTag*>(tag)->Proceed(ok);
        }
    }

    void GatewayServer::AcceptLoop()
    {
        while (running_.load())
        {
            fd_set read_set;
            FD_ZERO(&read_set);
            FD_SET(listen_sock_, &read_set);

            timeval timeout{};
            timeout.tv_sec = 0;
            timeout.tv_usec = 200 * 1000;

            const int ready = select(static_cast<int>(listen_sock_) + 1, &read_set, nullptr, nullptr, &timeout);
            if (!running_.load()) break;
            if (ready <= 0) continue;

            SocketHandle client = ::accept(listen_sock_, nullptr, nullptr);
            if (client == kInvalidSocket)
            {
                if (!running_.load()) break;
                continue;
            }

            net::SetNoDelay(client);
            net::SetRecvTimeout(client, 500);
            {
                std::lock_guard<std::mutex> lock(clients_mutex_);
                clients_.insert(client);
            }
            connection_threads_.emplace_back(&GatewayServer::ServeConnection, this, client);
        }
    }

    void GatewayServer::ServeConnection(SocketHandle sock)
    {
        websocket::HttpRequest request;
        std::string leftover;
        std::string error;

        if (!websocket::ReadHttpRequest(sock, request, leftover, error))
        {
            LOG_WARN("HTTP 请求解析失败: {}", error);
            net::Close(sock);
            std::lock_guard<std::mutex> lock(clients_mutex_);
            clients_.erase(sock);
            return;
        }

        // 每个连接都留一条接入日志：一旦客户端拿到 404，可据此判断请求是否真的到了网关，
        // 以及到达时的 Host/Origin/路径是什么。
        LOG_INFO("HTTP 请求: {} {} {} Host={} Origin={} UA={} upgrade={}",
                 Sanitize(request.method), Sanitize(request.raw_target), Sanitize(request.version),
                 Sanitize(request.Header("host")), Sanitize(request.Header("origin")),
                 Sanitize(request.Header("user-agent"), 128),
                 request.IsWebSocketUpgrade() ? "yes" : "no");

        if (!request.IsWebSocketUpgrade())
        {
            HandlePlainHttp(sock, request);
            net::Close(sock);
            std::lock_guard<std::mutex> lock(clients_mutex_);
            clients_.erase(sock);
            return;
        }

        if (!IsWebSocketPath(request.path))
        {
            LOG_WARN("拒绝 WebSocket 升级：不支持的路径 {}（仅支持 / 与 /ws）", Sanitize(request.path));
            websocket::SendHttpResponse(sock, 404, "Not Found", "application/json",
                                        R"({"error":"not found","message":"WebSocket 升级仅支持 / 与 /ws","websocket_paths":["/","/ws"]})",
                                        GatewayMarkerHeaders());
            net::Close(sock);
            std::lock_guard<std::mutex> lock(clients_mutex_);
            clients_.erase(sock);
            return;
        }

        if (!websocket::Upgrade(sock, request, error, GatewayMarkerHeaders()))
        {
            LOG_WARN("WebSocket 握手失败: {}", error);
            websocket::SendHttpResponse(sock, 400, "Bad Request", "text/plain",
                                        "websocket handshake failed: " + error,
                                        GatewayMarkerHeaders());
            net::Close(sock);
            std::lock_guard<std::mutex> lock(clients_mutex_);
            clients_.erase(sock);
            return;
        }
        LOG_INFO("WebSocket 握手完成: path={} host={} origin={}", Sanitize(request.path),
                 Sanitize(request.Header("host")), Sanitize(request.Header("origin")));

        websocket::Connection ws(sock, leftover);
        SessionState session;
        session.last_refill = std::chrono::steady_clock::now();
        session.tokens = static_cast<double>(options_.rate_limit_burst);

        // 握手时带 token（?token=xxx 或 Authorization: Bearer xxx）可直接跳过 auth 消息
        std::string handshake_token = request.QueryParam("token");
        if (handshake_token.empty())
        {
            const std::string authorization = request.Header("authorization");
            constexpr const char* kBearer = "Bearer ";
            if (authorization.rfind(kBearer, 0) == 0)
            {
                handshake_token = authorization.substr(std::strlen(kBearer));
            }
        }

        bool token_ok = false;
        if (!handshake_token.empty())
        {
            Jwt::Claims claims;
            std::string verify_error;
            if (Jwt::Verify(handshake_token, options_.jwt_secret, claims, verify_error))
            {
                session.steam_id = claims.steam_id;
                session.token = handshake_token;
                session.expires_at = claims.expires_at;
                token_ok = true;
            }
            else
            {
                LOG_WARN("握手令牌校验失败: {}", verify_error);
            }
        }

        {
            nlohmann::json hello;
            hello["type"] = "hello";
            hello["server"] = "Gateway";
            hello["version"] = SERVICE_VERSION;
            hello["authenticated"] = token_ok;
            hello["mock_ticket"] = options_.allow_mock_ticket;
            if (token_ok)
            {
                hello["steam_id"] = session.steam_id;
            }
            SendJson(ws, hello.dump());
        }

        while (running_.load())
        {
            std::string message;
            if (!ws.ReadMessage(message))
            {
                break;
            }
            if (!HandleMessage(ws, session, message))
            {
                break;
            }
        }

        ws.SendClose(static_cast<uint16_t>(session.steam_id == 0 ? kClosePolicyViolation : kCloseNormal),
                     "bye");
        net::Close(sock);

        std::lock_guard<std::mutex> lock(clients_mutex_);
        clients_.erase(sock);
        LOG_INFO("接入连接关闭 steam_id={}", session.steam_id);
    }

    bool GatewayServer::HandleMessage(websocket::Connection& ws, SessionState& session,
                                      const std::string& text)
    {
        nlohmann::json message;
        try
        {
            message = nlohmann::json::parse(text);
        }
        catch (const std::exception&)
        {
            SendError(ws, std::string(), GatewayError::BAD_REQUEST, "消息不是合法 JSON");
            return true;
        }

        if (!message.is_object())
        {
            SendError(ws, std::string(), GatewayError::BAD_REQUEST, "消息必须是 JSON 对象");
            return true;
        }

        const std::string type = message.value("type", std::string());
        const std::string request_id = message.value("id", std::string());

        if (!ConsumeRateToken(session))
        {
            SendError(ws, request_id, GatewayError::RATE_LIMITED, "请求过于频繁，请稍后重试");
            return true;
        }

        if (type == "ping")
        {
            nlohmann::json pong;
            pong["type"] = "pong";
            pong["id"] = request_id;
            pong["ts"] = message.value("ts", static_cast<int64_t>(0));
            SendJson(ws, pong.dump());
            return true;
        }

        if (type == "auth")
        {
            HandleAuth(ws, session, message.value("ticket", std::string()), request_id);
            return true;
        }

        if (type == "call")
        {
            HandleCall(ws, session, text);
            return true;
        }

        SendError(ws, request_id, GatewayError::BAD_REQUEST,
                  "未知消息类型: " + Sanitize(type, 32));
        return true;
    }

    void GatewayServer::HandleAuth(websocket::Connection& ws, SessionState& session,
                                   const std::string& ticket, const std::string& request_id)
    {
        TicketValidationResult result;
        if (IsMockTicket(ticket))
        {
            if (!options_.allow_mock_ticket || !mock_validator_)
            {
                SendError(ws, request_id, GatewayError::FORBIDDEN,
                          "开发期 mock 票据已禁用（gateway.allow_mock_ticket=false）");
                return;
            }
            result = mock_validator_->Validate(ticket);
        }
        else
        {
            result = web_api_validator_->Validate(ticket);
        }

        if (!result.ok)
        {
            LOG_WARN("票据校验失败 validator={} reason={}", result.validator,
                     Sanitize(result.reason));
            SendError(ws, request_id, GatewayError::UNAUTHORIZED, "票据校验失败: " + result.reason);
            return;
        }

        session.steam_id = result.steam_id;
        session.token = Jwt::Sign(result.steam_id, options_.jwt_secret, options_.token_ttl_seconds);
        session.expires_at = NowSeconds() + options_.token_ttl_seconds;

        nlohmann::json response;
        response["type"] = "auth_ok";
        response["id"] = request_id;
        response["steam_id"] = result.steam_id;
        response["token"] = session.token;
        response["expires_in"] = options_.token_ttl_seconds;
        response["validator"] = result.validator;
        SendJson(ws, response.dump());

        LOG_INFO("登录成功 steam_id={} validator={}", result.steam_id, result.validator);
    }

    void GatewayServer::HandleCall(websocket::Connection& ws, SessionState& session,
                                   const std::string& body)
    {
        nlohmann::json message;
        try
        {
            message = nlohmann::json::parse(body);
        }
        catch (const std::exception&)
        {
            SendError(ws, std::string(), GatewayError::BAD_REQUEST, "消息不是合法 JSON");
            return;
        }

        const std::string request_id = message.value("id", std::string());
        const std::string service = message.value("service", std::string());
        const std::string method = message.value("method", std::string());
        const std::string payload_base64 = message.value("payload", std::string());

        if (session.steam_id == 0)
        {
            SendError(ws, request_id, GatewayError::UNAUTHORIZED, "请先发送 auth 消息获取 token");
            return;
        }
        if (request_id.empty())
        {
            SendError(ws, request_id, GatewayError::BAD_REQUEST, "call 消息必须携带唯一 id");
            return;
        }
        if (service.empty() || (method.empty() && message.value("path", std::string()).empty()))
        {
            SendError(ws, request_id, GatewayError::BAD_REQUEST, "call 消息缺少 service/method");
            return;
        }

        // 时间戳可选：带了就校验偏移，防重放窗口外的旧请求
        if (message.contains("ts") && message["ts"].is_number_integer())
        {
            const int64_t client_ts = message["ts"].get<int64_t>();
            const int64_t skew_ms = (NowSeconds() * 1000) - client_ts;
            const int64_t window_ms = static_cast<int64_t>(options_.replay_window_seconds) * 1000;
            if (skew_ms > window_ms || skew_ms < -window_ms)
            {
                SendError(ws, request_id, GatewayError::REPLAY_DETECTED,
                          "请求时间戳超出允许窗口（" + std::to_string(options_.replay_window_seconds) + "s）");
                return;
            }
        }

        std::string replay_error;
        if (!MarkRequestOnce(session.steam_id, request_id, replay_error))
        {
            SendError(ws, request_id, GatewayError::REPLAY_DETECTED, replay_error);
            return;
        }

        std::string target;
        std::shared_ptr<Upstream> upstream = ResolveUpstream(service, target);
        if (!upstream)
        {
            SendError(ws, request_id, GatewayError::NOT_FOUND,
                      "未配置的下游服务: " + Sanitize(service, 64));
            return;
        }

        std::string payload;
        if (!Codec::Base64Decode(payload_base64, payload))
        {
            SendError(ws, request_id, GatewayError::BAD_REQUEST, "payload 不是合法 base64");
            return;
        }

        std::string path = message.value("path", std::string());
        if (path.empty())
        {
            // 约定：proto package 与服务名一致，方法全路径 = /Package.Service/Method
            path = "/" + service + "." + service + "/" + method;
        }

        auto call = std::make_shared<UnaryCallState>();
        call->context.AddMetadata("x-steam-id", std::to_string(session.steam_id));
        call->context.AddMetadata("x-request-id", request_id);
        call->context.AddMetadata("x-gateway-token", session.token);
        call->context.AddMetadata("x-gateway-source", "websocket");
        call->context.set_deadline(std::chrono::system_clock::now() +
                                   std::chrono::milliseconds(options_.rpc_timeout_ms));

        if (!payload.empty())
        {
            grpc::Slice slice(payload.data(), payload.size());
            call->request = grpc::ByteBuffer(&slice, 1);
        }

        const auto begin = std::chrono::steady_clock::now();
        call->reader = upstream->stub->PrepareUnaryCall(&call->context, path, call->request,
                                                       completion_queue_.get());
        call->reader->StartCall();
        call->reader->Finish(&call->response, &call->status, call.get());

        bool completed = false;
        {
            std::unique_lock<std::mutex> lock(call->mutex);
            completed = call->cv.wait_for(lock, std::chrono::milliseconds(options_.rpc_timeout_ms + 1000),
                                          [&call] { return call->done; });
            if (!completed)
            {
                lock.unlock();
                call->context.TryCancel();
                lock.lock();
                completed = call->cv.wait_for(lock, std::chrono::seconds(1), [&call] { return call->done; });
            }
        }

        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - begin)
                                    .count();

        if (!completed)
        {
            LOG_ERROR("下游调用超时 service={} method={} target={}", service, method, target);
            SendError(ws, request_id, GatewayError::SERVICE_UNAVAILABLE, "下游服务响应超时");
            return;
        }

        const grpc::Status status = call->status;
        if (!status.ok())
        {
            LOG_WARN("转发失败 service={} method={} target={} grpc_code={} detail={}", service, method,
                     target, static_cast<int>(status.error_code()), Sanitize(status.error_message()));
            SendError(ws, request_id, GatewayError::UPSTREAM_ERROR,
                      "下游调用失败(" + std::to_string(static_cast<int>(status.error_code())) + "): " +
                          status.error_message());
            return;
        }

        std::string response_bytes;
        {
            std::vector<grpc::Slice> slices;
            call->response.Dump(&slices);
            for (const auto& slice : slices)
            {
                response_bytes.append(reinterpret_cast<const char*>(slice.begin()), slice.size());
            }
        }

        nlohmann::json result;
        result["type"] = "result";
        result["id"] = request_id;
        result["service"] = service;
        result["method"] = method;
        result["status"] = 0;  // 传输层成功；业务错误码在 payload 内
        result["payload"] = Codec::Base64Encode(response_bytes);
        result["elapsed_ms"] = static_cast<int64_t>(elapsed_ms);
        SendJson(ws, result.dump());

        LOG_INFO("转发成功 steam_id={} service={} method={} bytes={} elapsed={}ms", session.steam_id,
                 service, method, response_bytes.size(), elapsed_ms);
    }

    bool GatewayServer::ConsumeRateToken(SessionState& session)
    {
        const auto now = std::chrono::steady_clock::now();
        const double elapsed =
            std::chrono::duration<double>(now - session.last_refill).count();
        session.last_refill = now;

        const double burst = static_cast<double>(std::max(1, options_.rate_limit_burst));
        session.tokens = std::min(burst, session.tokens + elapsed * std::max(1, options_.rate_limit_per_second));
        if (session.tokens < 1.0)
        {
            return false;
        }
        session.tokens -= 1.0;
        return true;
    }

    bool GatewayServer::MarkRequestOnce(uint64_t steam_id, const std::string& request_id,
                                        std::string& error)
    {
        const std::string key = "gw:replay:" + std::to_string(steam_id) + ":" + request_id;

        if (redis_available_)
        {
            try
            {
                auto conn = RedisPool::Instance().GetConnection();
                if (conn)
                {
                    const bool inserted = conn->set(key, "1",
                                                    std::chrono::seconds(options_.replay_window_seconds),
                                                    sw::redis::UpdateType::NOT_EXIST);
                    if (!inserted)
                    {
                        error = "重复的请求 id（防重放命中）";
                        return false;
                    }
                    return true;
                }
            }
            catch (const std::exception& e)
            {
                LOG_WARN("Redis 防重放不可用，临时降级到进程内: {}", e.what());
                redis_available_ = false;
            }
        }

        const int64_t now = NowSeconds();
        std::lock_guard<std::mutex> lock(replay_mutex_);
        for (auto it = replay_seen_.begin(); it != replay_seen_.end();)
        {
            if (it->second <= now)
            {
                it = replay_seen_.erase(it);
            }
            else
            {
                ++it;
            }
        }
        if (replay_seen_.find(key) != replay_seen_.end())
        {
            error = "重复的请求 id（防重放命中）";
            return false;
        }
        replay_seen_.emplace(key, now + options_.replay_window_seconds);
        return true;
    }

    std::shared_ptr<GatewayServer::Upstream> GatewayServer::ResolveUpstream(const std::string& service,
                                                                          std::string& target)
    {
        const auto found = options_.services.find(service);
        if (found == options_.services.end() || found->second.empty())
        {
            return nullptr;
        }
        target = found->second;

        {
            std::lock_guard<std::mutex> lock(upstream_mutex_);
            const auto cached = upstreams_.find(target);
            if (cached != upstreams_.end())
            {
                return cached->second;
            }
        }

        grpc::ChannelArguments arguments;
        arguments.SetMaxReceiveMessageSize(16 * 1024 * 1024);
        arguments.SetMaxSendMessageSize(16 * 1024 * 1024);
        arguments.SetInt(GRPC_ARG_ENABLE_RETRIES, 0);

        auto upstream = std::make_shared<Upstream>();
        upstream->channel = grpc::CreateCustomChannel(target, grpc::InsecureChannelCredentials(), arguments);
        upstream->stub = std::make_shared<grpc::GenericStub>(upstream->channel);

        std::lock_guard<std::mutex> lock(upstream_mutex_);
        upstreams_[target] = upstream;
        LOG_INFO("建立到下游 {} 的 gRPC 通道", target);
        return upstream;
    }

    void GatewayServer::HandleHealthz(SocketHandle sock)
    {
        nlohmann::json health;
        health["service"] = "Gateway";
        health["version"] = SERVICE_VERSION;
        health["uptime_seconds"] =
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started_at_)
                .count();
        health["mock_ticket"] = options_.allow_mock_ticket;
        health["replay_store"] = redis_available_ ? "redis" : "memory";

        bool all_up = true;
        nlohmann::json services = nlohmann::json::object();
        for (const auto& [name, address] : options_.services)
        {
            const size_t colon = address.rfind(':');
            bool up = false;
            if (colon != std::string::npos)
            {
                const std::string host = address.substr(0, colon);
                const int port = std::atoi(address.c_str() + colon + 1);
                up = net::TcpProbe(host.empty() || host == "0.0.0.0" ? "127.0.0.1" : host,
                                   static_cast<uint16_t>(port), 200);
            }
            if (!up) all_up = false;

            nlohmann::json entry;
            entry["target"] = address;
            entry["tcp"] = up ? "up" : "down";
            services[name] = entry;
        }
        health["services"] = services;
        health["status"] = all_up ? "ok" : "degraded";

        websocket::SendHttpResponse(sock, all_up ? 200 : 503, all_up ? "OK" : "Service Unavailable",
                                    "application/json", health.dump(), GatewayMarkerHeaders());
    }

    void GatewayServer::HandlePlainHttp(SocketHandle sock, const websocket::HttpRequest& request)
    {
        if (request.path == "/healthz" || request.path == "/health")
        {
            HandleHealthz(sock);
            return;
        }
        if (request.path == "/" || request.path.empty())
        {
            nlohmann::json body;
            body["service"] = "Gateway";
            body["transport"] = "websocket";
            body["websocket_paths"] = {"/", "/ws"};
            body["health"] = "/healthz";
            websocket::SendHttpResponse(sock, 200, "OK", "application/json", body.dump(),
                                        GatewayMarkerHeaders());
            return;
        }
        if (IsWebSocketPath(request.path))
        {
            // 浏览器/curl 直接 GET /ws 时给出明确的 426，而不是容易误判的 404
            websocket::SendHttpResponse(
                sock, 426, "Upgrade Required", "application/json",
                R"({"error":"upgrade required","message":"该路径仅接受 WebSocket 升级（Upgrade: websocket）"})",
                GatewayMarkerHeaders() + "Upgrade: websocket\r\n");
            return;
        }

        websocket::SendHttpResponse(
            sock, 404, "Not Found", "application/json",
            R"({"error":"not found","websocket_paths":["/","/ws"],"health":"/healthz"})",
            GatewayMarkerHeaders());
    }

    void GatewayServer::SendError(websocket::Connection& ws, const std::string& request_id,
                                  int32_t code, const std::string& message)
    {
        nlohmann::json error;
        error["type"] = "error";
        error["id"] = request_id;
        error["code"] = code;
        error["message"] = message;
        SendJson(ws, error.dump());
    }

    void GatewayServer::SendJson(websocket::Connection& ws, const std::string& payload)
    {
        if (!ws.SendText(payload))
        {
            LOG_WARN("发送 WebSocket 消息失败: {}", ws.error());
        }
    }
} // namespace gateway
