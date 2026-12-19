#include "UI/HUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"

void UHUDWidget::BuildContent(UCanvasPanel* Root)
{
    StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
    StatusText->SetText(FText::FromString(TEXT("HP 100/100  MP 100  Gold 0  Floor 1")));
    StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f)));
    PlaceOnCanvas(Root, StatusText, FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(32.0f, 24.0f));
}

void UHUDWidget::SetStatus(int32 Floor, int32 Health, int32 Mana, int32 Gold)
{
    if (!StatusText)
    {
        return;
    }

    StatusText->SetText(FText::FromString(
        FString::Printf(TEXT("HP %d/100  MP %d  Gold %d  Floor %d"), Health, Mana, Gold, Floor)));
}
