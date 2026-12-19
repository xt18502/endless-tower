#include "UI/HUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"

void UHUDWidget::BuildContent(UCanvasPanel* Root)
{
    StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
    StatusText->SetText(FText::FromString(TEXT("Floor 1  Gold 0")));
    StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.85f, 0.85f, 1.0f)));
    PlaceOnCanvas(Root, StatusText, FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(32.0f, 24.0f));

    PlayerHealthText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PlayerHealthText"));
    PlayerHealthText->SetText(FText::FromString(TEXT("玩家 HP --")));
    PlayerHealthText->SetColorAndOpacity(FSlateColor(FLinearColor(0.4f, 1.0f, 0.4f, 1.0f)));
    PlaceOnCanvas(Root, PlayerHealthText, FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(32.0f, 52.0f));

    DummyHealthText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DummyHealthText"));
    DummyHealthText->SetText(FText::FromString(TEXT("假人 HP --")));
    DummyHealthText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.55f, 0.35f, 1.0f)));
    PlaceOnCanvas(Root, DummyHealthText, FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(32.0f, 80.0f));

    ProgressText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ProgressText"));
    ProgressText->SetText(FText::FromString(TEXT("金币 --  等级 --")));
    ProgressText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.9f, 0.4f, 1.0f)));
    PlaceOnCanvas(Root, ProgressText, FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(32.0f, 108.0f));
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

void UHUDWidget::SetPlayerHealth(float Health, float MaxHealth)
{
    if (!PlayerHealthText)
    {
        return;
    }

    PlayerHealthText->SetText(FText::FromString(
        FString::Printf(TEXT("玩家 HP %.0f/%.0f"), Health, MaxHealth)));
}

void UHUDWidget::SetDummyHealth(float Health, float MaxHealth)
{
    if (!DummyHealthText)
    {
        return;
    }

    DummyHealthText->SetText(FText::FromString(
        FString::Printf(TEXT("假人 HP %.0f/%.0f"), Health, MaxHealth)));
}

void UHUDWidget::SetPlayerProgress(int64 Gold, int32 Level)
{
    if (!ProgressText)
    {
        return;
    }

    const FString GoldText = (Gold >= 0) ? FString::Printf(TEXT("%lld"), Gold) : FString(TEXT("--"));
    const FString LevelText = (Level >= 0) ? FString::Printf(TEXT("%d"), Level) : FString(TEXT("--"));

    ProgressText->SetText(FText::FromString(
        FString::Printf(TEXT("金币 %s  等级 %s"), *GoldText, *LevelText)));
}
