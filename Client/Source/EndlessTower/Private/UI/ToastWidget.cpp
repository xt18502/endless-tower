#include "UI/ToastWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "TimerManager.h"

void UToastWidget::BuildContent(UCanvasPanel* Root)
{
    MessageText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MessageText"));
    MessageText->SetText(FText::GetEmpty());
    MessageText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    MessageText->SetJustification(ETextJustify::Center);

    // 底部居中
    PlaceOnCanvas(Root, MessageText, FVector2D(0.5f, 1.0f), FVector2D(0.5f, 1.0f), FVector2D(0.0f, -96.0f));

    SetVisibility(ESlateVisibility::Collapsed);
}

void UToastWidget::ShowMessage(const FText& Message, float Duration, const FLinearColor& Color)
{
    if (!MessageText)
    {
        return;
    }

    MessageText->SetText(Message);
    MessageText->SetColorAndOpacity(FSlateColor(Color));
    SetVisibility(ESlateVisibility::HitTestInvisible);

    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(HideTimer);
        if (Duration > 0.0f)
        {
            World->GetTimerManager().SetTimer(HideTimer, this, &UToastWidget::HandleHide, Duration, false);
        }
    }
}

void UToastWidget::HandleHide()
{
    SetVisibility(ESlateVisibility::Collapsed);
}

void UToastWidget::NativeDestruct()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(HideTimer);
    }

    Super::NativeDestruct();
}
