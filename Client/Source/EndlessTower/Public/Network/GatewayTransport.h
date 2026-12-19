#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Network/GatewayDefines.h"
#include "Network/GatewayEnvelope.h"
#include "Templates/Function.h"

class IWebSocket;

/** result / error 帧回调；投递前已切回 GameThread */
using FOnGatewayFrame = TFunction<void(const FGatewayFrame&)>;

/** hello 帧回调 */
using FOnGatewayHello = TFunction<void(const FGatewayFrame&)>;

/** 连接状态变化回调 */
using FOnGatewayStateChanged = TFunction<void(bool bConnected, const FString& Reason)>;

/** token 携带方式：auth 帧（推荐）/ 握手 query / 握手 Authorization 头 */
enum class EGatewayTokenCarrier : uint8
{
    AuthFrame,
    Query,
    Header
};

/**
 * 网关传输层（协议 v1）。
 *
 * - 只与网关（8000）保持一条 WebSocket，业务服务 8001–8009 不直连；
 * - 帧为 JSON 信封，payload 为 base64(protobuf 原始字节)，本层只搬运字节、不解析业务消息；
 * - call.id 用 UUID 生成，300s 内唯一；重试由调用方发新请求（本层不会复用 id）；
 * - 客户端按网关配额（默认 30/s、burst 60）做发送节流，超限时排队而不是直接丢弃；
 * - 内置应用层心跳：每 HeartbeatIntervalSeconds 发 ping，连续 2 次无 pong 判定断线重连；
 * - 所有回调统一切回 GameThread。
 *
 * 线程约定：除 WebSocket 自身回调外，公开方法都必须在 GameThread 调用。
 */
class ENDLESSTOWER_API FGatewayTransport : public TSharedFromThis<FGatewayTransport, ESPMode::ThreadSafe>
{
public:
    struct FOptions
    {
        FString Url = TEXT("ws://127.0.0.1:8000");
        int32 MaxReconnectAttempts = 3;
        float ReconnectDelaySeconds = 2.0f;
        float HeartbeatIntervalSeconds = 25.0f;
        int32 RateLimitPerSecond = 30;
        int32 RateLimitBurst = 60;
    };

    static TSharedRef<FGatewayTransport, ESPMode::ThreadSafe> Create(const FOptions& InOptions);

    /** protobuf 开关是否打开；关闭时不建立连接，所有请求立即返回 GATEWAY_DISABLED */
    static constexpr bool IsEnabled() { return EndlessTowerGateway::bProtobufEnabled; }

    ~FGatewayTransport();

    /**
     * 建立连接。Carrier 为 Query/Header 时先用已有 JWT 握手（hello.authenticated=true），
     * 为 AuthFrame 时连接后再发 auth 帧。
     */
    void Connect(EGatewayTokenCarrier Carrier = EGatewayTokenCarrier::AuthFrame, const FString& Token = FString());
    void Disconnect();

    bool IsConnected() const { return bConnected; }
    bool IsAuthenticated() const { return bAuthenticated; }

    /** 发送 auth 帧；ticket 开发期为 mock:<steam_id>，生产为 Steam hex 票据 */
    FString SendAuth(const FString& Ticket, FOnGatewayFrame OnResponse);

    /**
     * 发送 call 帧。Service/Method 取 proto 的服务名与方法名；
     * Payload 为已序列化的 protobuf 请求体（空载荷会被下游判为缺失消息）。
     * PathOverride 非空时写入 path 字段，覆盖默认 /<package>.<service>/<method>。
     */
    FString SendCall(
        const FString& Service,
        const FString& Method,
        const TArray<uint8>& Payload,
        FOnGatewayFrame OnResponse,
        const FString& PathOverride = FString());

    /** 手动发一次 ping（连接期间由心跳自动发送） */
    void SendPing();

    const FString& GetUrl() const { return Options.Url; }
    FString GetToken() const { return Token; }
    uint64 GetSteamId() const { return SteamId; }

    FOnGatewayHello OnHello;
    FOnGatewayStateChanged OnStateChanged;

private:
    explicit FGatewayTransport(const FOptions& InOptions);

    void ConnectSocket();
    void HandleConnected();
    void HandleMessage(const FString& RawMessage);
    void HandleClosed(const FString& Reason);
    void HandleConnectionError(const FString& Error);

    bool Dispatch(const FString& Id, const FString& FrameJson);
    void FailAllPending(int32 Code, const FString& Reason);
    void ScheduleReconnect();

    void StartHeartbeat();
    void StopHeartbeat();
    bool TickHeartbeat(float DeltaTime);
    bool TickDrain(float DeltaTime);
    bool TryConsumeToken();

    FString BuildConnectUrl() const;

    TSharedPtr<IWebSocket> Socket;
    TMap<FString, FOnGatewayFrame> Pending;

    struct FQueuedFrame
    {
        FString Id;
        FString Json;
    };
    TArray<FQueuedFrame> SendQueue;

    FOptions Options;
    FString Token;
    uint64 SteamId = 0;

    EGatewayTokenCarrier ConnectCarrier = EGatewayTokenCarrier::AuthFrame;
    FString ConnectToken;

    FTSTicker::FDelegateHandle ReconnectHandle;
    FTSTicker::FDelegateHandle HeartbeatHandle;
    FTSTicker::FDelegateHandle DrainHandle;

    double AvailableTokens = 0.0;
    double LastRefillSeconds = 0.0;
    int32 OutstandingPings = 0;

    int32 ReconnectAttemptsLeft = 0;
    bool bConnected = false;
    bool bAuthenticated = false;
    bool bShuttingDown = false;

    static constexpr int32 MaxQueuedFrames = 256;
};
