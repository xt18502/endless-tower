#include "UI/LoadingWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"

void ULoadingWidget::BuildContent(UCanvasPanel* Root)
{
    MessageText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LoadingMessageText"));
    MessageText->SetText(FText::FromString(TEXT("加载中...")));
    MessageText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    MessageText->SetJustification(ETextJustify::Center);

    PlaceOnCanvas(Root, MessageText, FVector2D(0.5f, 0.5f), FVector2D(0.5f, 0.5f));

    SetVisibility(ESlateVisibility::Collapsed);
}

void ULoadingWidget::SetMessage(const FText& Message)
{
    if (MessageText)
    {
        MessageText->SetText(Message);
    }
}
