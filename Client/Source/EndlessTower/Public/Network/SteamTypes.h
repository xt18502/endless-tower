#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// Steam 平台相关调用的客户端数据结构（8007）。
// 与 Server/Common/proto/steam.proto 的 ValidateSessionResponse 对齐。
// ---------------------------------------------------------------------------

struct FSteamSessionResult
{
    // 服务端返回的会话是否有效；请求失败时保持 false，并用 FNetworkResult 说明原因
    bool bValid = false;
};
