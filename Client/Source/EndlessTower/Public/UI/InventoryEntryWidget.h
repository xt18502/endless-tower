#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Network/ItemTypes.h"
#include "InventoryEntryWidget.generated.h"

class UTextBlock;

// ---------------------------------------------------------------------------
// 背包列表里的单条道具（纯展示，无逻辑）。
//
// 编辑器步骤：
//   1. 新建 WBP_InventoryEntry，父类选 InventoryEntryWidget；
//   2. 里面放三个 TextBlock，分别命名为 ItemNameText / QuantityText / DetailText
//      （DetailText 可以不放，用 BindWidgetOptional）；
//   3. 把它设给 WBP_InventoryPanel 的 EntryWidgetClass。
// 缺控件会在 UMG 编译期报 BindWidget 错误，不会在运行时静默失败。
// ---------------------------------------------------------------------------
UCLASS()
class ENDLESSTOWER_API UInventoryEntryWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // 堆叠视图（材料、消耗品等）：count 就是真实片数，直接展示
    void SetupFromStack(const FInventoryStack& Stack);
    // 实体视图（塔之石等装备）
    void SetupFromItem(const FInventoryItem& Item);

protected:
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> ItemNameText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> QuantityText;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> DetailText;
};
