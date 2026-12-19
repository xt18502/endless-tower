#include "Network/ServiceClients.h"

#include "Network/ClientErrorCodes.h"
#include "Network/GatewayEnvelope.h"

namespace
{
    // 请求体字段名：文档只给了字段含义（如 GenerateFloor 的 floor_number / player_tags / pcg_version），
    // 未给网关侧 JSON 字段名，统一收敛在这里，契约确认后只改此处。
    const TCHAR* const FieldCurrentExp = TEXT("current_exp");
    const TCHAR* const FieldFloorNumber = TEXT("floor_number");
    const TCHAR* const FieldPlayerTags = TEXT("player_tags");
    const TCHAR* const FieldPcgVersion = TEXT("pcg_version");
}

FServiceClientBase::FServiceClientBase(TSharedPtr<FGatewayTransport, ESPMode::ThreadSafe> InTransport, FString InMessagePrefix)
    : Transport(MoveTemp(InTransport))
    , MessagePrefix(MoveTemp(InMessagePrefix))
{
}

FString FServiceClientBase::MakeMessageId(const FString& Method) const
{
    return FString::Printf(TEXT("%s.%s"), *MessagePrefix, *Method);
}

int32 FServiceClientBase::CallRaw(const FString& MessageId, const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse) const
{
    if (!Transport.IsValid())
    {
        FGatewayEnvelope Failure;
        Failure.bIsResponse = true;
        Failure.MessageId = MessageId;
        Failure.Code = ETErrorCode::SERVICE_UNAVAILABLE;
        Failure.ErrorMessage = TEXT("传输层未初始化");
        if (OnResponse)
        {
            OnResponse(Failure);
        }
        return 0;
    }

    return Transport->SendRequest(MessageId, Payload, MoveTemp(OnResponse));
}

int32 FServiceClientBase::Call(const FString& Method, const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse) const
{
    return CallRaw(MakeMessageId(Method), Payload, MoveTemp(OnResponse));
}

int32 FAuthServiceClient::Login(const FString& AuthSessionTicket, FOnGatewayResponse OnResponse)
{
    const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
    Payload->SetStringField(GatewayPayloadFields::AuthSessionTicket, AuthSessionTicket);
    return Call(TEXT("Login"), Payload, MoveTemp(OnResponse));
}

int32 FCharacterServiceClient::LevelUp(int64 CurrentExp, FOnGatewayResponse OnResponse)
{
    const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
    Payload->SetNumberField(FieldCurrentExp, static_cast<double>(CurrentExp));
    return Call(TEXT("LevelUp"), Payload, MoveTemp(OnResponse));
}

int32 FSkillServiceClient::GetLibrary(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getLibrary"), nullptr, MoveTemp(OnResponse));
}

int32 FSkillServiceClient::Unlock(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("unlock"), Payload, MoveTemp(OnResponse));
}

int32 FSkillServiceClient::Equip(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("equip"), Payload, MoveTemp(OnResponse));
}

int32 FSkillServiceClient::BuildSave(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("buildSave"), Payload, MoveTemp(OnResponse));
}

int32 FSkillServiceClient::BuildShare(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("buildShare"), Payload, MoveTemp(OnResponse));
}

int32 FSkillServiceClient::BuildImport(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("buildImport"), Payload, MoveTemp(OnResponse));
}

int32 FSkillServiceClient::ProficiencyQuery(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("proficiencyQuery"), Payload, MoveTemp(OnResponse));
}

int32 FTowerServiceClient::GetProgress(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getProgress"), nullptr, MoveTemp(OnResponse));
}

int32 FTowerServiceClient::GenerateFloor(int32 FloorNumber, const TArray<FString>& PlayerTags, const FString& PcgVersion, FOnGatewayResponse OnResponse)
{
    const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
    Payload->SetNumberField(FieldFloorNumber, static_cast<double>(FloorNumber));
    Payload->SetStringField(FieldPcgVersion, PcgVersion);

    TArray<TSharedPtr<FJsonValue>> TagValues;
    TagValues.Reserve(PlayerTags.Num());
    for (const FString& Tag : PlayerTags)
    {
        TagValues.Add(MakeShared<FJsonValueString>(Tag));
    }
    Payload->SetArrayField(FieldPlayerTags, TagValues);

    return Call(TEXT("generateFloor"), Payload, MoveTemp(OnResponse));
}

int32 FTowerServiceClient::ReportLayout(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("reportLayout"), Payload, MoveTemp(OnResponse));
}

int32 FTowerServiceClient::EnterFloor(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("enterFloor"), Payload, MoveTemp(OnResponse));
}

int32 FTowerServiceClient::CompleteFloor(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("completeFloor"), Payload, MoveTemp(OnResponse));
}

int32 FCombatServiceClient::Begin(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("begin"), Payload, MoveTemp(OnResponse));
}

int32 FCombatServiceClient::Submit(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("submit"), Payload, MoveTemp(OnResponse));
}

int32 FSeasonServiceClient::GetInfo(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getInfo"), nullptr, MoveTemp(OnResponse));
}

int32 FSeasonServiceClient::GetPoints(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getPoints"), nullptr, MoveTemp(OnResponse));
}

int32 FSeasonServiceClient::GetRanking(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getRanking"), Payload, MoveTemp(OnResponse));
}

int32 FSeasonServiceClient::ClaimReward(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("claimReward"), Payload, MoveTemp(OnResponse));
}

int32 FSeasonServiceClient::GetClaimState(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getClaimState"), nullptr, MoveTemp(OnResponse));
}

int32 FTradeServiceClient::List(const TSharedPtr<FJsonObject>& Payload, FOnGatewayResponse OnResponse)
{
    return Call(TEXT("List"), Payload, MoveTemp(OnResponse));
}

int32 FSteamServiceClient::GetLoginTicket(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getLoginTicket"), nullptr, MoveTemp(OnResponse));
}

int32 FSteamServiceClient::GetAchievements(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getAchievements"), nullptr, MoveTemp(OnResponse));
}

int32 FSteamServiceClient::GetFriends(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getFriends"), nullptr, MoveTemp(OnResponse));
}

int32 FSteamServiceClient::GetOverlayState(FOnGatewayResponse OnResponse)
{
    return Call(TEXT("getOverlayState"), nullptr, MoveTemp(OnResponse));
}
