#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "UI/EndlessTowerWidgetBase.h"
#include "MainMenuWidget.generated.h"

class UButton;
class UTextBlock;
class UVerticalBox;

/** 主菜单：开始游戏 / 设置 / 退出，纯 C++ 构建，无 .uasset 依赖 */
UCLASS()
class ENDLESSTOWER_API UMainMenuWidget : public UEndlessTowerWidgetBase
{
    GENERATED_BODY()

public:
    void SetStatusText(const FText& InText);

protected:
    virtual void BuildContent(UCanvasPanel* Root) override;

    UFUNCTION()
    void HandleStartClicked();

    UFUNCTION()
    void HandleSettingsClicked();

    UFUNCTION()
    void HandleQuitClicked();

private:
    UButton* AddMenuButton(UVerticalBox* Box, const FString& Label, FName WidgetName);

    UPROPERTY()
    TObjectPtr<UTextBlock> StatusText;

    UPROPERTY()
    TObjectPtr<UButton> StartButton;

    UPROPERTY()
    TObjectPtr<UButton> SettingsButton;

    UPROPERTY()
    TObjectPtr<UButton> QuitButton;
};
