#pragma once

#include "CoreMinimal.h"

// 客户端直连的 8 个微服务（端口 8001–8008）。
// 枚举值即端口偏移，必须与服务端 Server/Config/service_config.json 一致。
enum class ENetworkService : uint8
{
    CharacterGrowth = 0, // 8001 CharacterGrowthService
    SkillSystem,         // 8002 SkillSystemService
    TowerClimb,          // 8003 TowerClimbService（同端口还有 MatchmakingService）
    Item,                // 8004 ItemService
    Season,              // 8005 SeasonService
    Cosmetic,            // 8006 CosmeticService
    Steam,               // 8007 SteamService
    AntiCheat,           // 8008 AntiCheatService
    Count
};

constexpr int32 NumNetworkServices = static_cast<int32>(ENetworkService::Count);

// 客户端传输层自身的错误码区间：服务端不会返回这些值，业务错误码见
// Server/Common/include/ErrorCode.h（0 成功，负数为业务失败）。
namespace NetworkError
{
    constexpr int32 Success = 0;
    constexpr int32 NotConnected = -1001;     // 未连接：未调用 ConnectToServer 或已断开
    constexpr int32 ChannelNotReady = -1002;  // 通道不可用：服务未启动/网络不可达
    constexpr int32 DeadlineExceeded = -1003; // 调用超时
    constexpr int32 InvalidEndpoint = -1004;  // 主机/端口配置非法
    constexpr int32 Unimplemented = -1005;    // 客户端尚未接入该业务调用
    constexpr int32 GrpcFailure = -1006;      // gRPC 层失败且服务端未给出 error_code
    constexpr int32 InvalidParameter = -1007; // 客户端前置校验不通过（参数非法），请求不会发出
    constexpr int32 CooldownActive = -1008;   // 客户端本地冷却/重试间隔未到，请求不会发出
    constexpr int32 ServiceUnimplemented = -1009; // 服务端未实现该 RPC（gRPC UNIMPLEMENTED），如当前 8006

    const TCHAR* ToString(int32 ErrorCode);
}

// 一次 RPC 的统一结果，所有 NetworkManager 回调都带上它。
// ErrorCode 语义：
//   0        成功（服务端响应 error_code == 0）
//   < 0      失败。业务错误码直接透传服务端响应里的 error_code；
//            -1001 起是 NetworkError 里的传输层错误。
// 默认值为失败码：任何忘记赋值的路径都不会被误当成成功。
struct FNetworkResult
{
    int32 ErrorCode = NetworkError::Unimplemented;
    FString ErrorMessage;

    bool IsOk() const { return ErrorCode == NetworkError::Success; }
};
