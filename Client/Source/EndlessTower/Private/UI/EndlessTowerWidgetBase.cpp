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

    if (UCanvasPanelSlot* Slot = Root->AddChildToCanvas(Widget))
    {
        Slot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
        Slot->SetAlignment(Alignment);
        Slot->SetPosition(Position);
        Slot->SetAutoSize(true);
    }
}
