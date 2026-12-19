#include "Network/GatewayEnvelope.h"

#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
    const TCHAR* const FieldType = TEXT("type");
    const TCHAR* const FieldId = TEXT("id");
    const TCHAR* const FieldTicket = TEXT("ticket");
    const TCHAR* const FieldSteamId = TEXT("steam_id");
    const TCHAR* const FieldToken = TEXT("token");
    const TCHAR* const FieldExpiresIn = TEXT("expires_in");
    const TCHAR* const FieldValidator = TEXT("validator");
    const TCHAR* const FieldServer = TEXT("server");
    const TCHAR* const FieldVersion = TEXT("version");
    const TCHAR* const FieldAuthenticated = TEXT("authenticated");
    const TCHAR* const FieldMockTicket = TEXT("mock_ticket");
    const TCHAR* const FieldService = TEXT("service");
    const TCHAR* const FieldMethod = TEXT("method");
    const TCHAR* const FieldPath = TEXT("path");
    const TCHAR* const FieldPayload = TEXT("payload");
    const TCHAR* const FieldTs = TEXT("ts");
    const TCHAR* const FieldStatus = TEXT("status");
    const TCHAR* const FieldElapsedMs = TEXT("elapsed_ms");
    const TCHAR* const FieldCode = TEXT("code");
    const TCHAR* const FieldMessage = TEXT("message");

    EGatewayFrameType ParseFrameType(const FString& InType)
    {
        if (InType == TEXT("hello")) return EGatewayFrameType::Hello;
        if (InType == TEXT("auth")) return EGatewayFrameType::Auth;
        if (InType == TEXT("auth_ok")) return EGatewayFrameType::AuthOk;
        if (InType == TEXT("call")) return EGatewayFrameType::Call;
        if (InType == TEXT("result")) return EGatewayFrameType::Result;
        if (InType == TEXT("error")) return EGatewayFrameType::Error;
        if (InType == TEXT("ping")) return EGatewayFrameType::Ping;
        if (InType == TEXT("pong")) return EGatewayFrameType::Pong;
        return EGatewayFrameType::Unknown;
    }

    const TCHAR* FrameTypeToString(EGatewayFrameType InType)
    {
        switch (InType)
        {
        case EGatewayFrameType::Auth: return TEXT("auth");
        case EGatewayFrameType::Call: return TEXT("call");
        case EGatewayFrameType::Ping: return TEXT("ping");
        default: return TEXT("");
        }
    }

    /**
     * steam_id 是 uint64，超出 JSON double 的精确表示范围（>2^53），
     * UE 的 FJsonSerializer 只能给出 double，因此从原文逐位取数字。
     */
    uint64 ParseUInt64FieldFromRawJson(const FString& Json, const TCHAR* FieldName)
    {
        const FString Key = FString::Printf(TEXT("\"%s\""), FieldName);
        const int32 KeyIndex = Json.Find(Key, ESearchCase::CaseSensitive);
        if (KeyIndex == INDEX_NONE)
        {
            return 0;
        }

        const int32 ColonIndex = Json.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, KeyIndex + Key.Len());
        if (ColonIndex == INDEX_NONE)
        {
            return 0;
        }

        int32 Cursor = ColonIndex + 1;
        while (Cursor < Json.Len() && FChar::IsWhitespace(Json[Cursor]))
        {
            ++Cursor;
        }

        uint64 Value = 0;
        bool bHasDigit = false;
        while (Cursor < Json.Len() && FChar::IsDigit(Json[Cursor]))
        {
            Value = Value * 10 + static_cast<uint64>(Json[Cursor] - TEXT('0'));
            bHasDigit = true;
            ++Cursor;
        }

        return bHasDigit ? Value : 0;
    }

    FString SerializeObject(const TSharedRef<FJsonObject>& Object)
    {
        FString OutJson;
        const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
        FJsonSerializer::Serialize(Object, Writer);
        return OutJson;
    }
}

FString FGatewayFrame::ToJsonString() const
{
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(FieldType, FrameTypeToString(Type));

    if (!Id.IsEmpty())
    {
        Root->SetStringField(FieldId, Id);
    }

    switch (Type)
    {
    case EGatewayFrameType::Auth:
        Root->SetStringField(FieldTicket, Ticket);
        break;

    case EGatewayFrameType::Call:
        Root->SetStringField(FieldService, Service);
        Root->SetStringField(FieldMethod, Method);
        if (!Path.IsEmpty())
        {
            Root->SetStringField(FieldPath, Path);
        }
        Root->SetStringField(FieldPayload, EncodePayload(Payload));
        if (TimestampMs != 0)
        {
            Root->SetNumberField(FieldTs, static_cast<double>(TimestampMs));
        }
        break;

    case EGatewayFrameType::Ping:
        if (TimestampMs != 0)
        {
            Root->SetNumberField(FieldTs, static_cast<double>(TimestampMs));
        }
        break;

    default:
        return FString();
    }

    return SerializeObject(Root);
}

bool FGatewayFrame::FromJsonString(const FString& InJson, FGatewayFrame& OutFrame)
{
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(InJson);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return false;
    }

    FString TypeText;
    if (!Root->TryGetStringField(FieldType, TypeText))
    {
        return false;
    }

    OutFrame = FGatewayFrame();
    OutFrame.Type = ParseFrameType(TypeText);
    Root->TryGetStringField(FieldId, OutFrame.Id);

    switch (OutFrame.Type)
    {
    case EGatewayFrameType::Hello:
        Root->TryGetStringField(FieldServer, OutFrame.Server);
        OutFrame.bAuthenticated = Root->HasTypedField<EJson::Boolean>(FieldAuthenticated) && Root->GetBoolField(FieldAuthenticated);
        OutFrame.bMockTicket = Root->HasTypedField<EJson::Boolean>(FieldMockTicket) && Root->GetBoolField(FieldMockTicket);
        if (Root->HasField(FieldVersion))
        {
            OutFrame.Version = static_cast<int32>(Root->GetNumberField(FieldVersion));
        }
        OutFrame.SteamId = ParseUInt64FieldFromRawJson(InJson, FieldSteamId);
        break;

    case EGatewayFrameType::AuthOk:
        Root->TryGetStringField(FieldToken, OutFrame.Token);
        Root->TryGetStringField(FieldValidator, OutFrame.Validator);
        if (Root->HasField(FieldExpiresIn))
        {
            OutFrame.ExpiresIn = static_cast<int32>(Root->GetNumberField(FieldExpiresIn));
        }
        OutFrame.SteamId = ParseUInt64FieldFromRawJson(InJson, FieldSteamId);
        break;

    case EGatewayFrameType::Result:
    {
        Root->TryGetStringField(FieldService, OutFrame.Service);
        Root->TryGetStringField(FieldMethod, OutFrame.Method);
        if (Root->HasField(FieldStatus))
        {
            OutFrame.Status = static_cast<int32>(Root->GetNumberField(FieldStatus));
        }
        if (Root->HasField(FieldElapsedMs))
        {
            OutFrame.ElapsedMs = static_cast<int64>(Root->GetNumberField(FieldElapsedMs));
        }
        FString PayloadBase64;
        if (Root->TryGetStringField(FieldPayload, PayloadBase64))
        {
            DecodePayload(PayloadBase64, OutFrame.Payload);
        }
        break;
    }

    case EGatewayFrameType::Error:
        Root->TryGetStringField(FieldMessage, OutFrame.Message);
        if (Root->HasField(FieldCode))
        {
            OutFrame.Code = static_cast<int32>(Root->GetNumberField(FieldCode));
        }
        break;

    case EGatewayFrameType::Pong:
        if (Root->HasField(FieldTs))
        {
            OutFrame.TimestampMs = static_cast<int64>(Root->GetNumberField(FieldTs));
        }
        break;

    default:
        break;
    }

    return true;
}

FString FGatewayFrame::EncodePayload(const TArray<uint8>& Bytes)
{
    return Bytes.Num() == 0 ? FString() : FBase64::Encode(Bytes);
}

bool FGatewayFrame::DecodePayload(const FString& InBase64, TArray<uint8>& OutBytes)
{
    OutBytes.Reset();
    if (InBase64.IsEmpty())
    {
        return true;
    }

    // 兼容 URL 安全字符集与省略填充
    FString Normalized = InBase64;
    Normalized.ReplaceInline(TEXT("-"), TEXT("+"));
    Normalized.ReplaceInline(TEXT("_"), TEXT("/"));
    while (Normalized.Len() % 4 != 0)
    {
        Normalized.AppendChar(TEXT('='));
    }

    return FBase64::Decode(Normalized, OutBytes);
}
