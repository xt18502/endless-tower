#pragma once

#include "CoreMinimal.h"

/**
 * 网关帧模型（协议 v1）。
 *
 * 帧 = JSON 信封，payload = base64(protobuf 原始字节)，见 gateway-protocol.md：
 *  - 客户端 → 网关：auth / call / ping
 *  - 网关 → 客户端：hello / auth_ok / result / error / pong
 *  - 所有信封带 type；id 由客户端生成（UUID），服务端在 auth_ok/result/error/pong 原样回带
 *  - call.id 在 (steam_id, id) 维度 300s 内唯一；要重试必须换新 id，业务幂等靠 payload 里的 idempotency_key
 *  - 传输层 status 固定 0；业务错误在 payload 反序列化后的 error_code 里
 */
enum class EGatewayFrameType : uint8
{
    Unknown,
    Hello,
    Auth,
    AuthOk,
    Call,
    Result,
    Error,
    Ping,
    Pong
};

struct ENDLESSTOWER_API FGatewayFrame
{
    EGatewayFrameType Type = EGatewayFrameType::Unknown;
    FString Id;

    // auth
    FString Ticket;

    // auth_ok
    uint64 SteamId = 0;
    FString Token;
    int32 ExpiresIn = 0;
    FString Validator;

    // hello
    FString Server;
    int32 Version = 0;
    bool bAuthenticated = false;
    bool bMockTicket = false;

    // call / result
    FString Service;
    FString Method;
    FString Path;           // 可选：覆盖默认 /<package>.<service>/<method>
    TArray<uint8> Payload;  // base64 解码后的 protobuf 字节
    int64 TimestampMs = 0;  // call.ts / ping.ts / pong.ts

    // result
    int32 Status = 0;       // 传输层状态，固定 0
    int64 ElapsedMs = 0;

    // error
    int32 Code = 0;
    FString Message;

    bool IsTransportOk() const { return Type == EGatewayFrameType::Result && Status == 0; }

    /** 生成 auth / call / ping 帧；其它类型返回空串 */
    FString ToJsonString() const;

    static bool FromJsonString(const FString& InJson, FGatewayFrame& OutFrame);

    /** 标准 base64（带填充），客户端发出的 payload 一律用它 */
    static FString EncodePayload(const TArray<uint8>& Bytes);

    /** 解码兼容 URL 安全字符集与省略填充 */
    static bool DecodePayload(const FString& InBase64, TArray<uint8>& OutBytes);
};
