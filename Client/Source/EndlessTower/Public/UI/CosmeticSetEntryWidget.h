#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Network/CosmeticTypes.h"
#include "CosmeticSetEntryWidget.generated.h"

class UTextBlock;

// 套装里的一个部位：只带展示需要的数据，Ownership 由 InventoryWidget 从库存状态归并后传入
struct FCosmeticPartView
{
    FString CosmeticID;
    uint32 Rarity = 0;
    ECosmeticState State = ECosmeticState::Unspecified;
    bool bCatalogued = true; // false = 库存里有、目录里没有，部位名直接用 cosmetic_id
};

// ---------------------------------------------------------------------------
// 外观页里的一个套装分组：套装名（set_id）+ 稀有度 + 各部位状态。
// 纯展示，无逻辑；数据全部来自 8006 目录/库存，缺失就不显示，不补占位条目。
//
// 编辑器步骤（没有 .uasset 无法自动完成，必须手工连）：
//   1. 新建 WBP_CosmeticSetEntry，父类选 CosmeticSetEntryWidget；
//   2. 里面放三个 TextBlock，分别命名为 SetNameText / RarityText / PartsText
//      （PartsText 用 BindWidgetOptional，可以不建，但建了才能看到各部位状态）；
//      PartsText 建议开启 Auto Wrap Text，三行文案都靠它显示；
//   3. 打开 WBP_InventoryPanel（父类 InventoryWidget），在 Class Defaults 里把
//      CosmeticSetWidgetClass 指到 WBP_CosmeticSetEntry；
//   4. 若想按稀有度着色，可在 WBP_CosmeticSetEntry 里自行给 RarityText 配色，
//      C++ 只负责按目录的 rarity 档位填文字（1 白 / 2 蓝 / 3 紫 / 4 金 / 5 红）。
// 缺 SetNameText / RarityText 会在 UMG 编译期报 BindWidget 错误，不会运行时静默失败。
// ---------------------------------------------------------------------------
UCLASS()
class ENDLESSTOWER_API UCosmeticSetEntryWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // bCatalogued=false 表示这组是“库存里有、目录里查不到”的条目，套装名与稀有度不猜
    void SetupFromSet(const FString& SetID, bool bCatalogued, const TArray<FCosmeticPartView>& Parts);

protected:
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> SetNameText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> RarityText;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> PartsText;
};
