#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "UI/EndlessTowerWidgetBase.h"
#include "ToastWidget.generated.h"

class UTextBlock;

/** 轻提示：底部居中显示一条消息，到时自动收起 */
UCLASS()
class ENDLESSTOWER_API UToastWidget : public UEndlessTowerWidgetBase
{
    GENERATED_BODY()

public:
    void ShowMessage(const FText& Message, float Duration = 2.0f, const FLinearColor& Color = FLinearColor::White);

protected:
    virtual void BuildContent(UCanvasPanel* Root) override;
    virtual void NativeDestruct() override;

private:
    void HandleHide();

    UPROPERTY()
    TObjectPtr<UTextBlock> MessageText;

    FTimerHandle HideTimer;
};
