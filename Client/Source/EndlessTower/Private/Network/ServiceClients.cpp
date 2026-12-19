#include "Network/ServiceClients.h"

#include "Network/ClientErrorCodes.h"

FServiceClientBase::FServiceClientBase(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport, FString InServiceName)
    : Transport(MoveTemp(InTransport))
    , ServiceName(MoveTemp(InServiceName))
{
}

FString FServiceClientBase::Call(const FString& Method, const TArray<uint8>& Payload, FOnGatewayFrame OnResponse) const
{
    return CallRaw(ServiceName, Method, Payload, MoveTemp(OnResponse));
}

FString FServiceClientBase::CallRaw(
    const FString& Service,
    const FString& Method,
    const TArray<uint8>& Payload,
    FOnGatewayFrame OnResponse,
    const FString& PathOverride) const
{
    if (!Transport.IsValid())
    {
        const FString Id = FString::Printf(TEXT("local-%s-%s"), *Service, *Method);

        FGatewayFrame Failure;
        Failure.Type = EGatewayFrameType::Error;
        Failure.Id = Id;
        Failure.Service = Service;
        Failure.Method = Method;
        Failure.Code = ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.Message = TEXT("传输层未初始化");
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return Id;
    }

    return Transport->SendCall(Service, Method, Payload, MoveTemp(OnResponse), PathOverride);
}
