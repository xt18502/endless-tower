#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "UI/EndlessTowerWidgetBase.h"
#include "LoadingWidget.generated.h"

class UTextBlock;

/** 加载遮罩占位：屏幕中央一行提示文字 */
UCLASS()
class ENDLESSTOWER_API ULoadingWidget : public UEndlessTowerWidgetBase
{
    GENERATED_BODY()

public:
    void SetMessage(const FText& Message);

protected:
    virtual void BuildContent(UCanvasPanel* Root) override;

private:
    UPROPERTY()
    TObjectPtr<UTextBlock> MessageText;
};
