#pragma once

#include <cstdint>

// 8002 技能变体解锁：
// - 普通变体消耗 1 本技能秘典；
// - 赛季变体消耗赛季材料 5 个。
// 赛季判定优先读 Config/skill_variants.json（见 VariantCatalog），
// 配置缺失或未收录该变体时回退 variant_id >= 1000 的号段规则。
inline constexpr uint32_t VARIANT_SEASON_ID_BASE = 1000;
inline constexpr uint32_t VARIANT_SKILL_TOME_ITEM_ID = 2001;
inline constexpr uint32_t VARIANT_SEASON_MATERIAL_ITEM_ID = 2002;
inline constexpr uint32_t VARIANT_SKILL_TOME_COST = 1;
inline constexpr uint32_t VARIANT_SEASON_MATERIAL_COST = 5;

inline bool IsSeasonVariant(uint32_t variant_id)
{
    return variant_id >= VARIANT_SEASON_ID_BASE;
}
