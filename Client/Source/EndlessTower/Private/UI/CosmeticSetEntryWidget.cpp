#include "UI/CosmeticSetEntryWidget.h"

#include "Components/TextBlock.h"
#include "UI/UIDataFormat.h"

void UCosmeticSetEntryWidget::SetupFromSet(const FString& SetID, bool bCatalogued,
    const TArray<FCosmeticPartView>& Parts)
{
    if (SetNameText)
    {
        if (!bCatalogued)
        {
            // 目录里查不到就不猜套装名，只说明来源
            SetNameText->SetText(FText::FromString(TEXT("目录未登记外观")));
        }
        else if (SetID.IsEmpty())
        {
            SetNameText->SetText(FText::FromString(TEXT("单件外观")));
        }
        else
        {
            SetNameText->SetText(FText::FromString(FString::Printf(TEXT("套装 %s"), *SetID)));
        }
    }

    if (RarityText)
    {
        uint32 MinRarity = 0;
        uint32 MaxRarity = 0;
        int32 OwnedCount = 0;
        int32 CataloguedCount = 0;
        for (const FCosmeticPartView& Part : Parts)
        {
            if (Part.State == ECosmeticState::Owned)
            {
                ++OwnedCount;
            }
            if (!Part.bCatalogued)
            {
                continue;
            }
            ++CataloguedCount;
            if (MinRarity == 0 || Part.Rarity < MinRarity)
            {
                MinRarity = Part.Rarity;
            }
            if (Part.Rarity > MaxRarity)
            {
                MaxRarity = Part.Rarity;
            }
        }

        FString RarityLabel;
        if (!bCatalogued || MaxRarity == 0)
        {
            RarityLabel = TEXT("稀有度未知");
        }
        else if (MinRarity == MaxRarity)
        {
            RarityLabel = TowerUI::FormatCosmeticRarity(MaxRarity).ToString();
        }
        else
        {
            // 目录规范里同一套装档位一致；真出现不一致就如实显示区间，不取单值糊过去
            RarityLabel = FString::Printf(TEXT("%s – %s"),
                *TowerUI::FormatCosmeticRarity(MinRarity).ToString(),
                *TowerUI::FormatCosmeticRarity(MaxRarity).ToString());
        }

        RarityText->SetText(FText::FromString(bCatalogued
            ? FString::Printf(TEXT("%s · 已拥有 %d/%d"), *RarityLabel, OwnedCount, CataloguedCount)
            : FString::Printf(TEXT("%s · 库存 %d 条"), *RarityLabel, Parts.Num())));
    }

    if (PartsText)
    {
        FString Lines;
        for (const FCosmeticPartView& Part : Parts)
        {
            const FString Label = Part.bCatalogued ? TowerUI::FormatCosmeticPart(Part.CosmeticID)
                                                   : Part.CosmeticID;
            if (!Lines.IsEmpty())
            {
                Lines += TEXT("\n");
            }
            Lines += FString::Printf(TEXT("%s · %s"), *Label,
                *TowerUI::FormatCosmeticState(Part.State).ToString());
        }
        PartsText->SetText(FText::FromString(Lines));
    }
}
