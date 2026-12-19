#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "EndlessTowerUISettings.generated.h"

class UUserWidget;

/**
 * 界面类配置（Project Settings → Game → Endless Tower UI）。
 *
 * 路由键 → Widget 类，默认指向四个原生 C++ 类，因此不配任何 .uasset 也能用；
 * 以后接 UMG 蓝图时，在这里把对应路由改成蓝图类即可，无需改代码。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Endless Tower UI"))
class ENDLESSTOWER_API UEndlessTowerUISettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UEndlessTowerUISettings();

    virtual FName GetCategoryName() const override;

    UPROPERTY(Config, EditAnywhere, Category = "Routes")
    TMap<FName, TSubclassOf<UUserWidget>> WidgetClasses;
};
