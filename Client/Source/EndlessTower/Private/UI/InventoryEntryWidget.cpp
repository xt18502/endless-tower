#include "UI/InventoryEntryWidget.h"

#include "Components/TextBlock.h"
#include "UI/UIDataFormat.h"

void UInventoryEntryWidget::SetupFromStack(const FInventoryStack& Stack)
{
    if (ItemNameText)
    {
        ItemNameText->SetText(TowerUI::FormatItemLabel(Stack.ItemID));
    }

    // 材料/消耗品的 count 是真实数量（材料单实例上限 999），原样显示，不做归一化
    if (QuantityText)
    {
        QuantityText->SetText(TowerUI::FormatQuantity(Stack.Count));
    }

    if (DetailText)
    {
        DetailText->SetText(FText::FromString(FString::Printf(
            TEXT("类型 %d · 容器 %d%s"), Stack.ItemType, Stack.Container,
            Stack.bBound ? TEXT(" · 已绑定") : TEXT(""))));
    }
}

void UInventoryEntryWidget::SetupFromItem(const FInventoryItem& Item)
{
    if (ItemNameText)
    {
        ItemNameText->SetText(TowerUI::FormatItemLabel(Item.ItemID));
    }

    if (QuantityText)
    {
        QuantityText->SetText(TowerUI::FormatQuantity(Item.Count));
    }

    if (DetailText)
    {
        // SlotIndex = -1 表示未装备
        DetailText->SetText(FText::FromString(FString::Printf(
            TEXT("槽位 %d%s"), Item.SlotIndex,
            Item.bBound ? TEXT(" · 已绑定") : TEXT(""))));
    }
}
