#pragma once

#include <cstdint>
#include <string>

// 道具读模型：本阶段先用静态目录 + 通用兜底，后续由配置中心/道具表替换。
struct ItemDefinition
{
    uint32_t item_id = 0;
    std::string name;
    uint32_t rarity = 1;
    uint32_t item_type = 0;
    uint32_t max_stack = 99;
    bool tradeable = true;
};

namespace ItemCatalog
{
inline bool Find(uint32_t item_id, ItemDefinition& definition)
{
    static const ItemDefinition kDefinitions[] = {
        {1001, "Tower Shard", 1, 1, 99, true},
        {1002, "Ember Blade", 2, 2, 1, true},
        {1003, "Frost Core", 3, 3, 20, true},
        {1004, "Season Token", 2, 4, 999, false},
        {1005, "Heart of the Tower", 4, 5, 1, false},
        // V2：技能秘典 / 赛季材料 / 突破材料
        {2001, "Skill Tome", 3, 6, 99, false},
        {2002, "Season Essence", 3, 7, 999, false},
        {3001, "Breakthrough Stone", 2, 3, 99, true},
    };

    if (item_id == 0)
    {
        return false;
    }

    for (const auto& item : kDefinitions)
    {
        if (item.item_id == item_id)
        {
            definition = item;
            return true;
        }
    }

    // 未登记道具的通用描述，保证 GetItemInfo 契约可用而不是 UNIMPLEMENTED
    definition = ItemDefinition{item_id, "Item#" + std::to_string(item_id), 1, 0, 99, true};
    return true;
}
}
