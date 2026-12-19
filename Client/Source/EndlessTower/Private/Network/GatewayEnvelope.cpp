#include "Network/GatewayEnvelope.h"

#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace GatewayEnvelopeFields
{
    const TCHAR* const MessageId = TEXT("msg");
    const TCHAR* const RequestId = TEXT("req_id");
    const TCHAR* const Sequence = TEXT("seq");
    const TCHAR* const Timestamp = TEXT("ts");
    const TCHAR* const SessionToken = TEXT("token");
    const TCHAR* const Payload = TEXT("data");
    const TCHAR* const Code = TEXT("code");
    const TCHAR* const ErrorMessage = TEXT("message");
}

namespace GatewayPayloadFields
{
    const TCHAR* const AuthSessionTicket = TEXT("session_ticket");
}

FString FGatewayEnvelope::ToJsonString() const
{
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();

    Root->SetStringField(GatewayEnvelopeFields::MessageId, MessageId);

    if (RequestId != 0)
    {
        Root->SetNumberField(GatewayEnvelopeFields::RequestId, static_cast<double>(RequestId));
    }
    if (Sequence != 0)
    {
        Root->SetNumberField(GatewayEnvelopeFields::Sequence, static_cast<double>(Sequence));
    }
    if (TimestampMs != 0)
    {
        Root->SetNumberField(GatewayEnvelopeFields::Timestamp, static_cast<double>(TimestampMs));
    }
    if (!SessionToken.IsEmpty())
    {
        Root->SetStringField(GatewayEnvelopeFields::SessionToken, SessionToken);
    }
    if (bIsResponse)
    {
        Root->SetNumberField(GatewayEnvelopeFields::Code, static_cast<double>(Code));
        if (!ErrorMessage.IsEmpty())
        {
            Root->SetStringField(GatewayEnvelopeFields::ErrorMessage, ErrorMessage);
        }
    }
    if (Payload.IsValid())
    {
        Root->SetObjectField(GatewayEnvelopeFields::Payload, Payload);
    }

    FString OutJson;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
    FJsonSerializer::Serialize(Root, Writer);
    return OutJson;
}

bool FGatewayEnvelope::FromJsonString(const FString& InJson, FGatewayEnvelope& OutEnvelope)
{
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(InJson);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return false;
    }

    OutEnvelope = FGatewayEnvelope();
    OutEnvelope.bIsResponse = true;

    Root->TryGetStringField(GatewayEnvelopeFields::MessageId, OutEnvelope.MessageId);
    Root->TryGetStringField(GatewayEnvelopeFields::SessionToken, OutEnvelope.SessionToken);
    Root->TryGetStringField(GatewayEnvelopeFields::ErrorMessage, OutEnvelope.ErrorMessage);

    if (Root->HasField(GatewayEnvelopeFields::RequestId))
    {
        OutEnvelope.RequestId = static_cast<int32>(Root->GetNumberField(GatewayEnvelopeFields::RequestId));
    }
    if (Root->HasField(GatewayEnvelopeFields::Sequence))
    {
        OutEnvelope.Sequence = static_cast<uint32>(Root->GetNumberField(GatewayEnvelopeFields::Sequence));
    }
    if (Root->HasField(GatewayEnvelopeFields::Timestamp))
    {
        OutEnvelope.TimestampMs = static_cast<int64>(Root->GetNumberField(GatewayEnvelopeFields::Timestamp));
    }
    if (Root->HasField(GatewayEnvelopeFields::Code))
    {
        OutEnvelope.Code = static_cast<int32>(Root->GetNumberField(GatewayEnvelopeFields::Code));
    }
    if (Root->HasTypedField<EJson::Object>(GatewayEnvelopeFields::Payload))
    {
        OutEnvelope.Payload = Root->GetObjectField(GatewayEnvelopeFields::Payload);
    }

    return true;
}
