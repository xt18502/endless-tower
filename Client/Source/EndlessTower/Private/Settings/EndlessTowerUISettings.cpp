#include "Settings/EndlessTowerUISettings.h"

#include "UI/HUDWidget.h"
#include "UI/LoadingWidget.h"
#include "UI/MainMenuWidget.h"
#include "UI/ToastWidget.h"
#include "UI/UIRoutes.h"

UEndlessTowerUISettings::UEndlessTowerUISettings()
{
    // 默认路由指向原生 C++ 类：不需要任何 .uasset 就能显示
    WidgetClasses.Add(UIRoutes::MainMenu, UMainMenuWidget::StaticClass());
    WidgetClasses.Add(UIRoutes::HUD, UHUDWidget::StaticClass());
    WidgetClasses.Add(UIRoutes::Toast, UToastWidget::StaticClass());
    WidgetClasses.Add(UIRoutes::Loading, ULoadingWidget::StaticClass());
}

FName UEndlessTowerUISettings::GetCategoryName() const
{
    return TEXT("Game");
}
