#pragma once

#include "CoreMinimal.h"
#include "Network/CosmeticTypes.h"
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

    // 外观稀有度档位（见《外观目录与编号规范》§4）：1 白 / 2 蓝 / 3 紫 / 4 金 / 5 红
    inline FText FormatCosmeticRarity(uint32 Rarity)
    {
        const TCHAR* Tier = TEXT("未知");
        switch (Rarity)
        {
        case 1: Tier = TEXT("白"); break;
        case 2: Tier = TEXT("蓝"); break;
        case 3: Tier = TEXT("紫"); break;
        case 4: Tier = TEXT("金"); break;
        case 5: Tier = TEXT("红"); break;
        default: break;
        }
        return FText::FromString(FString::Printf(TEXT("稀有度 %u（%s）"), Rarity, Tier));
    }

    // 库存状态：目录里有但库存没给状态时按“未拥有”显示，不猜成已拥有
    inline FText FormatCosmeticState(ECosmeticState State)
    {
        switch (State)
        {
        case ECosmeticState::Owned: return FText::FromString(TEXT("已拥有"));
        case ECosmeticState::Revoked: return FText::FromString(TEXT("已撤销"));
        default: return FText::FromString(TEXT("未拥有"));
        }
    }

    // 部位名取自 cosmetic_id 末段（cos_<setcode>_<part>，见规范 §3.2），不认识就原样显示末段
    inline FString FormatCosmeticPart(const FString& CosmeticID)
    {
        const int32 Index = CosmeticID.Find(TEXT("_"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
        if (Index == INDEX_NONE)
        {
            return CosmeticID;
        }
        const FString PartCode = CosmeticID.Mid(Index + 1);
        if (PartCode.IsEmpty())
        {
            return CosmeticID;
        }

        if (PartCode == TEXT("head")) { return TEXT("头"); }
        if (PartCode == TEXT("chest")) { return TEXT("胸甲"); }
        if (PartCode == TEXT("hands")) { return TEXT("手"); }
        if (PartCode == TEXT("legs")) { return TEXT("腿"); }
        if (PartCode == TEXT("feet")) { return TEXT("足"); }
        if (PartCode == TEXT("weapon")) { return TEXT("武器"); }
        return PartCode;
    }
}
