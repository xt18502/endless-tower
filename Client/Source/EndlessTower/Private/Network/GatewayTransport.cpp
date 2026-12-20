#include "Network/GatewayTransport.h"

#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "IWebSocket.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Network/ClientErrorCodes.h"
#include "WebSocketsModule.h"

namespace
{
    FString NewFrameId()
    {
        // 网关按 (steam_id, id) 做 300s 防重放，id 必须是新值：这里每次都用新 UUID
        return FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    }

    int64 NowMs()
    {
        return FDateTime::UtcNow().ToUnixTimestamp() * 1000;
    }
}

TSharedRef<FGatewayTransport, ESPMode::ThreadSafe> FGatewayTransport::Create(const FOptions& InOptions)
{
    return MakeShareable(new FGatewayTransport(InOptions));
}

FGatewayTransport::FGatewayTransport(const FOptions& InOptions)
    : Options(InOptions)
{
    // 空地址会让 WebSocket 报 "Bad protocol ''"：这里先兜一道，绝不把空串交给传输层
    Options.Url = Options.Url.TrimStartAndEnd();
    if (Options.Url.IsEmpty())
    {
        Options.Url = TEXT("ws://127.0.0.1:8000");
        UE_LOG(LogTemp, Warning, TEXT("GatewayTransport: 传入的网关地址为空，回退默认 %s"), *Options.Url);
    }

    Options.MaxReconnectAttempts = FMath::Max(0, Options.MaxReconnectAttempts);
    Options.HeartbeatIntervalSeconds = FMath::Max(1.0f, Options.HeartbeatIntervalSeconds);
    Options.RateLimitPerSecond = FMath::Max(1, Options.RateLimitPerSecond);
    Options.RateLimitBurst = FMath::Max(1, Options.RateLimitBurst);

    ReconnectAttemptsLeft = Options.MaxReconnectAttempts;
    AvailableTokens = static_cast<double>(Options.RateLimitBurst);
}

FGatewayTransport::~FGatewayTransport()
{
    Disconnect();
}

FString FGatewayTransport::BuildConnectUrl() const
{
    FString Result = Options.Url;
    if (ConnectCarrier == EGatewayTokenCarrier::Query && !ConnectToken.IsEmpty())
    {
        // token 是 HS256 JWT，只含 URL 安全字符，无需转义
        Result += Result.Contains(TEXT("?")) ? TEXT("&") : TEXT("?");
        Result += FString::Printf(TEXT("token=%s"), *ConnectToken);
    }
    return Result;
}

void FGatewayTransport::Connect(EGatewayTokenCarrier Carrier, const FString& InToken)
{
    if (!IsEnabled())
    {
        UE_LOG(LogTemp, Warning, TEXT("GatewayTransport: 网关未启用（ENDLESTOWER_WITH_PROTOBUF=0），跳过连接 %s"), *Options.Url);
        return;
    }

    bShuttingDown = false;
    ReconnectAttemptsLeft = Options.MaxReconnectAttempts;
    ConnectCarrier = Carrier;
    ConnectToken = InToken;
    ConnectSocket();
}

void FGatewayTransport::Disconnect()
{
    bShuttingDown = true;

    StopHeartbeat();

    if (ReconnectHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ReconnectHandle);
        ReconnectHandle.Reset();
    }
    if (DrainHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(DrainHandle);
        DrainHandle.Reset();
    }

    SendQueue.Reset();
    FailAllPending(ETErrorCode::SERVICE_UNAVAILABLE, TEXT("连接已关闭"));

    if (Socket.IsValid())
    {
        Socket->Close();
        Socket.Reset();
    }

    bConnected = false;
    bAuthenticated = false;
}

void FGatewayTransport::ConnectSocket()
{
    if (Socket.IsValid())
    {
        Socket->Close();
        Socket.Reset();
    }

    TMap<FString, FString> UpgradeHeaders;
    if (ConnectCarrier == EGatewayTokenCarrier::Header && !ConnectToken.IsEmpty())
    {
        UpgradeHeaders.Add(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ConnectToken));
    }

    const TWeakPtr<FGatewayTransport, ESPMode::ThreadSafe> WeakSelf = AsWeak();

    // 空串或非 ws/wss 地址会让 WebSockets 模块直接报 "Bad protocol ''"，这里提前拦截并回调失败
    const FString ConnectUrl = BuildConnectUrl();
    if (ConnectUrl.IsEmpty() || (!ConnectUrl.StartsWith(TEXT("ws://")) && !ConnectUrl.StartsWith(TEXT("wss://"))))
    {
        UE_LOG(LogTemp, Error, TEXT("GatewayTransport: 网关地址无效 '%s'，已取消连接（检查 [Network] GatewayUrl）"), *ConnectUrl);
        HandleConnectionError(FString::Printf(TEXT("网关地址无效：'%s'"), *ConnectUrl));
        return;
    }

    Socket = FWebSocketsModule::Get().CreateWebSocket(ConnectUrl, FString(), UpgradeHeaders);

    Socket->OnConnected().AddLambda([WeakSelf]()
    {
        if (const TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
        {
            AsyncTask(ENamedThreads::GameThread, [Self]() { Self->HandleConnected(); });
        }
    });

    Socket->OnConnectionError().AddLambda([WeakSelf](const FString& Error)
    {
        if (const TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
        {
            AsyncTask(ENamedThreads::GameThread, [Self, Error]() { Self->HandleConnectionError(Error); });
        }
    });

    Socket->OnClosed().AddLambda([WeakSelf](int32 /*StatusCode*/, const FString& Reason, bool /*bWasClean*/)
    {
        if (const TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
        {
            AsyncTask(ENamedThreads::GameThread, [Self, Reason]() { Self->HandleClosed(Reason); });
        }
    });

    Socket->OnMessage().AddLambda([WeakSelf](const FString& Message)
    {
        if (const TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
        {
            AsyncTask(ENamedThreads::GameThread, [Self, Message]() { Self->HandleMessage(Message); });
        }
    });

    Socket->Connect();
}

FString FGatewayTransport::SendAuth(const FString& Ticket, FOnGatewayFrame OnResponse)
{
    const FString Id = NewFrameId();

    if (!IsEnabled())
    {
        FGatewayFrame Disabled;
        Disabled.Type = EGatewayFrameType::Error;
        Disabled.Id = Id;
        Disabled.Code = ETClientErrorCode::GATEWAY_DISABLED;
        Disabled.Message = ETClientErrorCode::GetErrorMessage(Disabled.Code);
        if (OnResponse)
        {
            OnResponse(Disabled);
        }
        return Id;
    }

    FGatewayFrame Frame;
    Frame.Type = EGatewayFrameType::Auth;
    Frame.Id = Id;
    Frame.Ticket = Ticket;

    if (!Dispatch(Id, Frame.ToJsonString()))
    {
        FGatewayFrame Failure;
        Failure.Type = EGatewayFrameType::Error;
        Failure.Id = Id;
        Failure.Code = IsConnected() ? ETGatewayErrorCode::RATE_LIMITED : ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.Message = ETGatewayErrorCode::GetErrorMessage(Failure.Code);
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return Id;
    }

    Pending.Add(Id, MoveTemp(OnResponse));
    return Id;
}

FString FGatewayTransport::SendCall(
    const FString& Service,
    const FString& Method,
    const TArray<uint8>& Payload,
    FOnGatewayFrame OnResponse,
    const FString& PathOverride)
{
    const FString Id = NewFrameId();

    if (!IsEnabled())
    {
        FGatewayFrame Disabled;
        Disabled.Type = EGatewayFrameType::Error;
        Disabled.Id = Id;
        Disabled.Service = Service;
        Disabled.Method = Method;
        Disabled.Code = ETClientErrorCode::GATEWAY_DISABLED;
        Disabled.Message = ETClientErrorCode::GetErrorMessage(Disabled.Code);
        if (OnResponse)
        {
            OnResponse(Disabled);
        }
        return Id;
    }

    FGatewayFrame Frame;
    Frame.Type = EGatewayFrameType::Call;
    Frame.Id = Id;
    Frame.Service = Service;
    Frame.Method = Method;
    Frame.Path = PathOverride;
    Frame.Payload = Payload;
    Frame.TimestampMs = NowMs();

    if (!Dispatch(Id, Frame.ToJsonString()))
    {
        FGatewayFrame Failure;
        Failure.Type = EGatewayFrameType::Error;
        Failure.Id = Id;
        Failure.Service = Service;
        Failure.Method = Method;
        Failure.Code = IsConnected() ? ETGatewayErrorCode::RATE_LIMITED : ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.Message = ETGatewayErrorCode::GetErrorMessage(Failure.Code);
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return Id;
    }

    Pending.Add(Id, MoveTemp(OnResponse));
    return Id;
}

void FGatewayTransport::SendPing()
{
    if (!bConnected || !Socket.IsValid())
    {
        return;
    }

    const FString Id = NewFrameId();

    FGatewayFrame Frame;
    Frame.Type = EGatewayFrameType::Ping;
    Frame.Id = Id;
    Frame.TimestampMs = NowMs();

    Dispatch(Id, Frame.ToJsonString());
}

bool FGatewayTransport::Dispatch(const FString& Id, const FString& FrameJson)
{
    if (!bConnected || !Socket.IsValid())
    {
        return false;
    }

    if (TryConsumeToken())
    {
        Socket->Send(FrameJson);
        return true;
    }

    if (SendQueue.Num() >= MaxQueuedFrames)
    {
        return false;
    }

    SendQueue.Add(FQueuedFrame{ Id, FrameJson });

    if (!DrainHandle.IsValid())
    {
        const TWeakPtr<FGatewayTransport, ESPMode::ThreadSafe> WeakSelf = AsWeak();
        DrainHandle = FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateLambda([WeakSelf](float DeltaTime) -> bool
            {
                if (const TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
                {
                    return Self->TickDrain(DeltaTime);
                }
                return false;
            }),
            0.02f);
    }

    return true;
}

bool FGatewayTransport::TickDrain(float /*DeltaTime*/)
{
    if (!bConnected || !Socket.IsValid())
    {
        SendQueue.Reset();
        DrainHandle.Reset();
        return false;
    }

    while (SendQueue.Num() > 0 && TryConsumeToken())
    {
        const FQueuedFrame Frame = SendQueue[0];
        SendQueue.RemoveAt(0);
        Socket->Send(Frame.Json);
    }

    if (SendQueue.Num() == 0)
    {
        DrainHandle.Reset();
        return false;
    }

    return true;
}

bool FGatewayTransport::TryConsumeToken()
{
    const double Now = FPlatformTime::Seconds();
    if (LastRefillSeconds <= 0.0)
    {
        LastRefillSeconds = Now;
    }

    const double Elapsed = FMath::Max(0.0, Now - LastRefillSeconds);
    LastRefillSeconds = Now;
    AvailableTokens = FMath::Min(static_cast<double>(Options.RateLimitBurst),
                                  AvailableTokens + Elapsed * static_cast<double>(Options.RateLimitPerSecond));

    if (AvailableTokens < 1.0)
    {
        return false;
    }

    AvailableTokens -= 1.0;
    return true;
}

void FGatewayTransport::HandleConnected()
{
    if (bShuttingDown)
    {
        return;
    }

    bConnected = true;
    ReconnectAttemptsLeft = Options.MaxReconnectAttempts;
    AvailableTokens = static_cast<double>(Options.RateLimitBurst);
    LastRefillSeconds = FPlatformTime::Seconds();

    StartHeartbeat();

    if (OnStateChanged)
    {
        OnStateChanged(true, FString());
    }
}

void FGatewayTransport::HandleMessage(const FString& RawMessage)
{
    FGatewayFrame Frame;
    if (!FGatewayFrame::FromJsonString(RawMessage, Frame))
    {
        UE_LOG(LogTemp, Warning, TEXT("GatewayTransport: 非法的网关帧 %s"), *RawMessage);
        return;
    }

    switch (Frame.Type)
    {
    case EGatewayFrameType::Hello:
        bAuthenticated = Frame.bAuthenticated;
        if (bAuthenticated)
        {
            if (ConnectCarrier != EGatewayTokenCarrier::AuthFrame)
            {
                Token = ConnectToken;
            }
            SteamId = Frame.SteamId;
        }
        if (OnHello)
        {
            OnHello(Frame);
        }
        break;

    case EGatewayFrameType::AuthOk:
        Token = Frame.Token;
        SteamId = Frame.SteamId;
        bAuthenticated = true;
        break;

    case EGatewayFrameType::Pong:
        OutstandingPings = 0;
        break;

    case EGatewayFrameType::Error:
        if (Frame.Id.IsEmpty())
        {
            UE_LOG(LogTemp, Warning, TEXT("GatewayTransport: 网关错误 %d %s"), Frame.Code, *Frame.Message);
            return;
        }
        break;

    default:
        break;
    }

    FOnGatewayFrame* Found = Frame.Id.IsEmpty() ? nullptr : Pending.Find(Frame.Id);
    if (Found != nullptr)
    {
        FOnGatewayFrame Callback = MoveTemp(*Found);
        Pending.Remove(Frame.Id);
        if (Callback)
        {
            Callback(Frame);
        }
    }
}

void FGatewayTransport::HandleClosed(const FString& Reason)
{
    bConnected = false;
    bAuthenticated = false;
    SendQueue.Reset();
    StopHeartbeat();
    FailAllPending(ETErrorCode::SERVICE_UNAVAILABLE, Reason.IsEmpty() ? TEXT("连接已断开") : Reason);

    if (!bShuttingDown && OnStateChanged)
    {
        OnStateChanged(false, Reason);
    }

    ScheduleReconnect();
}

void FGatewayTransport::HandleConnectionError(const FString& Error)
{
    bConnected = false;
    bAuthenticated = false;
    SendQueue.Reset();
    StopHeartbeat();
    FailAllPending(ETErrorCode::SERVICE_UNAVAILABLE, Error);

    if (!bShuttingDown && OnStateChanged)
    {
        OnStateChanged(false, Error);
    }

    ScheduleReconnect();
}

void FGatewayTransport::FailAllPending(int32 Code, const FString& Reason)
{
    if (Pending.Num() == 0)
    {
        return;
    }

    TMap<FString, FOnGatewayFrame> Requests = MoveTemp(Pending);
    Pending.Reset();

    for (TPair<FString, FOnGatewayFrame>& Pair : Requests)
    {
        if (!Pair.Value)
        {
            continue;
        }

        FGatewayFrame Failure;
        Failure.Type = EGatewayFrameType::Error;
        Failure.Id = Pair.Key;
        Failure.Code = Code;
        Failure.Message = Reason;
        Pair.Value(Failure);
    }
}

void FGatewayTransport::ScheduleReconnect()
{
    if (bShuttingDown || ReconnectAttemptsLeft <= 0 || ReconnectHandle.IsValid())
    {
        return;
    }

    --ReconnectAttemptsLeft;

    const TWeakPtr<FGatewayTransport, ESPMode::ThreadSafe> WeakSelf = AsWeak();
    ReconnectHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateLambda([WeakSelf](float /*DeltaTime*/) -> bool
        {
            if (const TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
            {
                Self->ReconnectHandle.Reset();
                Self->ConnectSocket();
            }
            return false;
        }),
        Options.ReconnectDelaySeconds);
}

void FGatewayTransport::StartHeartbeat()
{
    StopHeartbeat();

    OutstandingPings = 0;

    const TWeakPtr<FGatewayTransport, ESPMode::ThreadSafe> WeakSelf = AsWeak();
    HeartbeatHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateLambda([WeakSelf](float DeltaTime) -> bool
        {
            if (const TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
            {
                return Self->TickHeartbeat(DeltaTime);
            }
            return false;
        }),
        Options.HeartbeatIntervalSeconds);
}

void FGatewayTransport::StopHeartbeat()
{
    if (HeartbeatHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(HeartbeatHandle);
        HeartbeatHandle.Reset();
    }
    OutstandingPings = 0;
}

bool FGatewayTransport::TickHeartbeat(float /*DeltaTime*/)
{
    if (!bConnected)
    {
        HeartbeatHandle.Reset();
        return false;
    }

    // 协议建议：连续 2 次无 pong 视为断线，交给关闭流程触发重连
    if (OutstandingPings >= 2)
    {
        UE_LOG(LogTemp, Warning, TEXT("GatewayTransport: 心跳超时，重连网关 %s"), *Options.Url);
        HeartbeatHandle.Reset();
        if (Socket.IsValid())
        {
            Socket->Close();
        }
        return false;
    }

    SendPing();
    ++OutstandingPings;
    return true;
}
