#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "EndlessTowerWidgetBase.generated.h"

class UCanvasPanel;

/**
 * 纯 C++ 界面基类：不依赖任何 .uasset。
 *
 * UUserWidget 默认从 WidgetBlueprint 取控件树；这里在 RebuildWidget 里自己建根 Canvas，
 * 再由子类 BuildContent 往根节点里放控件，所以 CreateWidget 传 C++ 类即可显示。
 */
UCLASS(Abstract)
class ENDLESSTOWER_API UEndlessTowerWidgetBase : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;

    /** 子类在这里构建控件树；WidgetTree 已就绪 */
    virtual void BuildContent(UCanvasPanel* Root) {}

    /** 便捷：把控件放到画布指定锚点，宽高自适应 */
    static void PlaceOnCanvas(UCanvasPanel* Root, UWidget* Widget, const FVector2D& Anchor, const FVector2D& Alignment, const FVector2D& Position = FVector2D::ZeroVector);
};
