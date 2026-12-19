#include "Network/GatewayTransport.h"

#include "Async/Async.h"
#include "IWebSocket.h"
#include "Misc/DateTime.h"
#include "Network/ClientErrorCodes.h"
#include "WebSocketsModule.h"

TSharedRef<FGatewayTransport, ESPMode::ThreadSafe> FGatewayTransport::Create(
    const FString& InUrl,
    int32 InMaxReconnectAttempts,
    float InReconnectDelaySeconds)
{
    return MakeShareable(new FGatewayTransport(InUrl, InMaxReconnectAttempts, InReconnectDelaySeconds));
}

FGatewayTransport::FGatewayTransport(const FString& InUrl, int32 InMaxReconnectAttempts, float InReconnectDelaySeconds)
    : Url(InUrl)
    , MaxReconnectAttempts(FMath::Max(0, InMaxReconnectAttempts))
    , ReconnectAttemptsLeft(FMath::Max(0, InMaxReconnectAttempts))
    , ReconnectDelaySeconds(FMath::Max(0.0f, InReconnectDelaySeconds))
{
}

FGatewayTransport::~FGatewayTransport()
{
    Disconnect();
}

void FGatewayTransport::Connect()
{
    bShuttingDown = false;
    ReconnectAttemptsLeft = MaxReconnectAttempts;
    ConnectSocket();
}

void FGatewayTransport::Disconnect()
{
    bShuttingDown = true;

    if (ReconnectHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ReconnectHandle);
        ReconnectHandle.Reset();
    }

    FailAllPending(ETErrorCode::SERVICE_UNAVAILABLE, TEXT("连接已关闭"));

    if (Socket.IsValid())
    {
        Socket->Close();
        Socket.Reset();
    }

    bConnected = false;
}

void FGatewayTransport::ConnectSocket()
{
    if (Socket.IsValid())
    {
        Socket->Close();
        Socket.Reset();
    }

    const TWeakPtr<FGatewayTransport, ESPMode::ThreadSafe> WeakSelf = AsWeak();
    Socket = FWebSocketsModule::Get().CreateWebSocket(Url, FString());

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

int32 FGatewayTransport::SendRequest(
    const FString& InMessageId,
    const TSharedPtr<FJsonObject>& InPayload,
    FOnGatewayResponse OnResponse)
{
    if (!bConnected || !Socket.IsValid())
    {
        FGatewayEnvelope Failure;
        Failure.bIsResponse = true;
        Failure.MessageId = InMessageId;
        Failure.Code = ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.ErrorMessage = ETErrorCode::GetErrorMessage(ETErrorCode::SERVICE_UNAVAILABLE);
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return 0;
    }

    const int32 RequestId = NextRequestId++;
    PendingRequests.Add(RequestId, MoveTemp(OnResponse));

    FGatewayEnvelope Envelope;
    Envelope.MessageId = InMessageId;
    Envelope.RequestId = RequestId;
    Envelope.Sequence = ++SendSequence;
    Envelope.TimestampMs = FDateTime::UtcNow().ToUnixTimestamp() * 1000;
    Envelope.SessionToken = SessionToken;
    Envelope.Payload = InPayload;

    Socket->Send(Envelope.ToJsonString());
    return RequestId;
}

void FGatewayTransport::HandleConnected()
{
    if (bShuttingDown)
    {
        return;
    }

    bConnected = true;
    ReconnectAttemptsLeft = MaxReconnectAttempts;

    if (OnStateChanged)
    {
        OnStateChanged(true, FString());
    }
}

void FGatewayTransport::HandleMessage(const FString& RawMessage)
{
    FGatewayEnvelope Envelope;
    if (!FGatewayEnvelope::FromJsonString(RawMessage, Envelope))
    {
        UE_LOG(LogTemp, Warning, TEXT("GatewayTransport: 非法的网关消息 %s"), *RawMessage);
        return;
    }

    if (!Envelope.SessionToken.IsEmpty())
    {
        SessionToken = Envelope.SessionToken;
    }

    if (Envelope.RequestId != 0)
    {
        FOnGatewayResponse Response;
        if (PendingRequests.RemoveAndCopyValue(Envelope.RequestId, Response))
        {
            if (Response)
            {
                Response(Envelope);
            }
            return;
        }
    }

    // 无对应请求：服务器推送
    if (OnPush)
    {
        OnPush(Envelope);
    }
}

void FGatewayTransport::HandleClosed(const FString& Reason)
{
    bConnected = false;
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
    FailAllPending(ETErrorCode::SERVICE_UNAVAILABLE, Error);

    if (!bShuttingDown && OnStateChanged)
    {
        OnStateChanged(false, Error);
    }

    ScheduleReconnect();
}

void FGatewayTransport::FailAllPending(int32 Code, const FString& Reason)
{
    if (PendingRequests.Num() == 0)
    {
        return;
    }

    TMap<int32, FOnGatewayResponse> Requests = MoveTemp(PendingRequests);
    PendingRequests.Reset();

    for (TPair<int32, FOnGatewayResponse>& Pair : Requests)
    {
        if (!Pair.Value)
        {
            continue;
        }

        FGatewayEnvelope Failure;
        Failure.bIsResponse = true;
        Failure.RequestId = Pair.Key;
        Failure.Code = Code;
        Failure.ErrorMessage = Reason;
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
        ReconnectDelaySeconds);
}
