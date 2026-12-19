#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Network/GatewayEnvelope.h"
#include "Templates/Function.h"

class IWebSocket;

/** 响应回调；投递前已切回 GameThread */
using FOnGatewayResponse = TFunction<void(const FGatewayEnvelope&)>;

/** 服务器主动推送回调（无对应请求） */
using FOnGatewayPush = TFunction<void(const FGatewayEnvelope&)>;

/** 连接状态变化回调 */
using FOnGatewayStateChanged = TFunction<void(bool bConnected, const FString& Reason)>;

/**
 * 网关传输层。
 *
 * 按架构约定（Doc/概要设计/…（可落地版）4.2、5.1）：
 *  - 客户端只与网关（8000）建立一条 WebSocket 长连接，不直连 8001–8009；
 *  - 消息按「消息号 + JSON 体」收发，本类只做传输、路由与请求/响应关联；
 *  - 所有回调统一切回 GameThread 再交给游戏层；
 *  - 会话令牌从登录响应透传，自动附加到后续消息（令牌携带方式待网关契约确认）。
 *
 * 线程约定：除 WebSocket 自身回调外，所有公开方法都必须在 GameThread 调用。
 */
class ENDLESSTOWER_API FGatewayTransport : public TSharedFromThis<FGatewayTransport, ESPMode::ThreadSafe>
{
public:
    static TSharedRef<FGatewayTransport, ESPMode::ThreadSafe> Create(
        const FString& InUrl,
        int32 InMaxReconnectAttempts,
        float InReconnectDelaySeconds);

    ~FGatewayTransport();

    void Connect();
    void Disconnect();
    bool IsConnected() const { return bConnected; }

    /**
     * 发送一条请求；返回请求序号（0 表示未发出）。
     * 未连接时立即以 SERVICE_UNAVAILABLE 回调，不再进入队列。
     */
    int32 SendRequest(
        const FString& InMessageId,
        const TSharedPtr<FJsonObject>& InPayload,
        FOnGatewayResponse OnResponse);

    const FString& GetUrl() const { return Url; }
    FString GetSessionToken() const { return SessionToken; }

    FOnGatewayPush OnPush;
    FOnGatewayStateChanged OnStateChanged;

private:
    FGatewayTransport(const FString& InUrl, int32 InMaxReconnectAttempts, float InReconnectDelaySeconds);

    void ConnectSocket();
    void HandleConnected();
    void HandleMessage(const FString& RawMessage);
    void HandleClosed(const FString& Reason);
    void HandleConnectionError(const FString& Error);

    void FailAllPending(int32 Code, const FString& Reason);
    void ScheduleReconnect();

    TSharedPtr<IWebSocket> Socket;
    TMap<int32, FOnGatewayResponse> PendingRequests;

    FString Url;
    FString SessionToken;

    int32 MaxReconnectAttempts = 3;
    int32 ReconnectAttemptsLeft = 0;
    float ReconnectDelaySeconds = 2.0f;
    FTSTicker::FDelegateHandle ReconnectHandle;

    int32 NextRequestId = 1;
    uint32 SendSequence = 0;
    bool bConnected = false;
    bool bShuttingDown = false;
};
