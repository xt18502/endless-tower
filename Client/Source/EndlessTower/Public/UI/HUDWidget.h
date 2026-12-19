#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "UI/EndlessTowerWidgetBase.h"
#include "HUDWidget.generated.h"

class UTextBlock;

/** HUD 占位：左上角显示层数/资源，下面两行显示玩家与假人血量 */
UCLASS()
class ENDLESSTOWER_API UHUDWidget : public UEndlessTowerWidgetBase
{
    GENERATED_BODY()

public:
    void SetStatus(int32 Floor, int32 Health, int32 Mana, int32 Gold);
    void SetPlayerHealth(float Health, float MaxHealth);
    void SetDummyHealth(float Health, float MaxHealth);
    /** 网关返回的金币/等级；负值表示未知（显示 --） */
    void SetPlayerProgress(int64 Gold, int32 Level);

protected:
    virtual void BuildContent(UCanvasPanel* Root) override;

private:
    UPROPERTY()
    TObjectPtr<UTextBlock> StatusText;

    UPROPERTY()
    TObjectPtr<UTextBlock> PlayerHealthText;

    UPROPERTY()
    TObjectPtr<UTextBlock> DummyHealthText;

    UPROPERTY()
    TObjectPtr<UTextBlock> ProgressText;
};
