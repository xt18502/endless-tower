#pragma once

#include "CoreMinimal.h"
#include "Network/NetworkTypes.h"

// ---------------------------------------------------------------------------
// 三块界面共用的格式化帮助函数。
// 只做“把已有数据变成文案”，不产生任何数据：背包/邮件里没有名称表（数据表未接入），
// 所以道具一律显示为 #item_id，避免客户端编造物品名。
// ---------------------------------------------------------------------------
namespace TowerUI
{
    inline FText FormatError(const TCHAR* Prefix, const FNetworkResult& Result)
    {
        if (Result.ErrorMessage.IsEmpty())
        {
            return FText::FromString(FString::Printf(TEXT("%s（错误码 %d）"), Prefix, Result.ErrorCode));
        }
        return FText::FromString(FString::Printf(TEXT("%s（错误码 %d）：%s"), Prefix, Result.ErrorCode, *Result.ErrorMessage));
    }

    inline FText FormatItemLabel(uint32 ItemID)
    {
        return FText::FromString(FString::Printf(TEXT("道具 #%u"), ItemID));
    }

    inline FText FormatQuantity(uint32 Count)
    {
        return FText::FromString(FString::Printf(TEXT("x%u"), Count));
    }

    // 邮件过期时间：0 表示永久；服务端给的是 Unix 秒
    inline FText FormatExpiry(int64 ExpiresAt)
    {
        if (ExpiresAt <= 0)
        {
            return FText::FromString(TEXT("永久"));
        }
        return FText::FromString(FString::Printf(TEXT("到期 %s"),
            *FDateTime::FromUnixTimestamp(ExpiresAt).ToString(TEXT("%Y-%m-%d %H:%M"))));
    }
}
