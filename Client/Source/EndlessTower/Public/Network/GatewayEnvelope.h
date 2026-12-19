#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * 网关消息信封（客户端 ↔ 网关）。
 *
 * 文档已定的部分（Doc/概要设计/…（可落地版）4.2、5.1）：
 *  - 客户端只与网关（8000）建立一条 WebSocket 长连接，消息为「消息号 + JSON 体」；
 *  - 错误为「统一错误码 + 人类可读 message」，错误码口径见 ClientErrorCodes.h；
 *  - 写操作携带客户端序号 + 时间戳，由网关限流防重放；
 *  - 登录由客户端提交 Steam 会话票据，网关校验后签发会话令牌。
 *
 * 文档未定的部分：字段名、令牌携带方式、请求关联 id、端点路径等。
 * 这些名字全部收敛在下面两个命名空间里，网关契约确认后只改这一处，
 * 待确认清单见 Client/Docs/接入层契约待确认项.md。
 */
namespace GatewayEnvelopeFields
{
    extern const TCHAR* const MessageId;       // 消息号（示例：Auth.Login / tower.generateFloor）
    extern const TCHAR* const RequestId;       // 请求序号，用于响应与请求关联
    extern const TCHAR* const Sequence;        // 写操作客户端序号（防重放）
    extern const TCHAR* const Timestamp;       // 客户端时间戳（毫秒）
    extern const TCHAR* const SessionToken;    // 会话令牌
    extern const TCHAR* const Payload;         // JSON 体
    extern const TCHAR* const Code;            // 统一错误码
    extern const TCHAR* const ErrorMessage;    // 人类可读错误信息
}

namespace GatewayPayloadFields
{
    extern const TCHAR* const AuthSessionTicket;   // Auth.Login 的 Steam 会话票据
}

/** 网关消息；回调递给游戏层时已处于 GameThread */
struct ENDLESSTOWER_API FGatewayEnvelope
{
    FString MessageId;
    int32 RequestId = 0;
    uint32 Sequence = 0;
    int64 TimestampMs = 0;
    FString SessionToken;
    int32 Code = 0;
    FString ErrorMessage;
    TSharedPtr<FJsonObject> Payload;

    /** 该信封是否为响应（响应才带 code/message 字段） */
    bool bIsResponse = false;

    bool IsSuccess() const { return Code == 0; }

    FString ToJsonString() const;

    /** 解析失败返回 false（非法 JSON / 缺少对象根节点） */
    static bool FromJsonString(const FString& InJson, FGatewayEnvelope& OutEnvelope);
};
