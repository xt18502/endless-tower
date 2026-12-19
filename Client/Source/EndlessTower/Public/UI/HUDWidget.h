#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "UI/EndlessTowerWidgetBase.h"
#include "HUDWidget.generated.h"

class UTextBlock;

/** HUD 占位：左上角显示层数/血量/蓝量/金币 */
UCLASS()
class ENDLESSTOWER_API UHUDWidget : public UEndlessTowerWidgetBase
{
    GENERATED_BODY()

public:
    void SetStatus(int32 Floor, int32 Health, int32 Mana, int32 Gold);

protected:
    virtual void BuildContent(UCanvasPanel* Root) override;

private:
    UPROPERTY()
    TObjectPtr<UTextBlock> StatusText;
};
