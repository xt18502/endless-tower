#include "UI/EndlessTowerWidgetBase.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"

TSharedRef<SWidget> UEndlessTowerWidgetBase::RebuildWidget()
{
    if (WidgetTree && WidgetTree->RootWidget == nullptr)
    {
        UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
        WidgetTree->RootWidget = Root;
        BuildContent(Root);
    }

    return Super::RebuildWidget();
}

void UEndlessTowerWidgetBase::PlaceOnCanvas(UCanvasPanel* Root, UWidget* Widget, const FVector2D& Anchor, const FVector2D& Alignment, const FVector2D& Position)
{
    if (!Root || !Widget)
    {
        return;
    }

    // 注意：局部变量不能叫 Slot，会遮蔽 UWidget::Slot（UE 5.9 视为错误 C4458）
    if (UCanvasPanelSlot* CanvasSlot = Root->AddChildToCanvas(Widget))
    {
        CanvasSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
        CanvasSlot->SetAlignment(Alignment);
        CanvasSlot->SetPosition(Position);
        CanvasSlot->SetAutoSize(true);
    }
}
