#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// 成长类调用的客户端数据结构（8001 突破 / 8002 技能变体解锁）。
// 字段与 Server/Common/proto/character_growth.proto、skill_system.proto 的
// BreakthroughRequest/Response、UnlockVariantRequest/Response 对齐；
// 真正的 pb 结构由 protoc 生成，这里只放客户端自用的映射结果。
// ---------------------------------------------------------------------------

// 突破节点与材料消耗（Doc：基础上限 60，在 60/70/80/90/100/110 各突破 1 次，每次 +10；
// 每次消耗塔之心核 2/3/2/3/2/3，必成）。客户端只做前置校验，扣除由服务端原子执行。
namespace BreakthroughRule
{
    inline constexpr uint32 NodeLevels[] = { 60, 70, 80, 90, 100, 110 };
    inline constexpr uint32 NodeCoreCosts[] = { 2, 3, 2, 3, 2, 3 };
    inline constexpr uint32 LevelStep = 10;
    // 塔之心核 item_id（2026-12-22 定稿编号）
    inline constexpr uint32 HeartCoreItemID = 3001;

    inline constexpr int32 NodeCount = static_cast<int32>(sizeof(NodeLevels) / sizeof(NodeLevels[0]));

    // 返回节点下标，非突破点返回 INDEX_NONE
    inline int32 FindNodeIndex(uint32 CurrentLevel)
    {
        for (int32 Index = 0; Index < NodeCount; ++Index)
        {
            if (NodeLevels[Index] == CurrentLevel)
            {
                return Index;
            }
        }
        return INDEX_NONE;
    }
}

// 变体解锁材料（Doc：每个常驻变体 1 本技能秘典；每个赛季变体 5 个赛季材料）
namespace VariantUnlockRule
{
    inline constexpr uint32 SkillTomeItemID = 2001;
    inline constexpr uint32 SeasonMaterialItemID = 2002;
    inline constexpr uint32 TomeCost = 1;
    inline constexpr uint32 SeasonMaterialCost = 5;
}

struct FBreakthroughResult
{
    uint32 NewLevel = 0;
    uint32 BreakthroughCount = 0;
    bool bReplayed = false;
};

// 变体解锁请求。UnlockVariantRequest 里只有 skill_id/variant_id，
// 材料数量是客户端侧的前置校验：调用方传入本地已知持有量，不足则不发请求。
struct FVariantUnlockRequest
{
    uint32 SkillID = 0;
    uint32 VariantID = 0;
    // true = 赛季变体（消耗赛季材料 2002 × 5）；false = 常驻变体（消耗技能秘典 2001 × 1）
    bool bSeasonVariant = false;
    uint32 OwnedTomeCount = 0;
    uint32 OwnedSeasonMaterialCount = 0;
};

struct FVariantUnlockResult
{
    bool bUnlocked = false;
    uint32 UnlockedVariantCount = 0;
};
