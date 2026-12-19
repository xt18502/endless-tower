#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "UObject/NoExportTypes.h"
#include "UI/UIRoutes.h"
#include "UIManager.generated.h"

class UUserWidget;
class UToastWidget;
class APlayerController;
class UWorld;

/**
 * 界面管理：路由 + 栈 + ZOrder + 输入模式。
 *
 * - 路由键见 UI/UIRoutes.h，Widget 类由 UEndlessTowerUISettings 配置（默认原生 C++ 类，无 .uasset 依赖）；
 * - 界面实例缓存在 UPROPERTY 容器里，随 UIManager（GameInstance 持有）一起被 GC 追踪；
 * - 输入模式统一经 ApplyInputMode 作用到本地 PlayerController。
 */
UCLASS()
class ENDLESSTOWER_API UUIManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // 路由
    UUserWidget* ShowRoute(FName Route, EUIInputMode InputMode = EUIInputMode::UIOnly);
    void HideRoute(FName Route);
    void PushRoute(FName Route, EUIInputMode InputMode = EUIInputMode::UIOnly);
    bool PopRoute();
    UUserWidget* GetRouteWidget(FName Route) const;
    FName GetTopRoute() const;

    // 输入模式
    void SetInputMode(EUIInputMode InputMode, UUserWidget* FocusWidget = nullptr);
    EUIInputMode GetInputMode() const { return CurrentInputMode; }

    // 既有调用点（GameMode 等）
    void ShowMainMenu();
    void ShowLoadingScreen();
    void HideAllUI();
    void ShowNotification(const FString& Message, float Duration = 3.0f);
    void ShowError(const FString& Message, float Duration = 5.0f);
    void ShowSuccess(const FString& Message, float Duration = 3.0f);
    void UpdateHUD(int32 Floor, int32 Health, int32 Mana, int32 Gold);
    void ShowHUD(bool bShow);

    /** 原型用：分别刷新玩家与假人的血量显示 */
    void UpdatePlayerHealthHUD(float Health, float MaxHealth);
    void UpdateDummyHealthHUD(float Health, float MaxHealth);

    /** 网关数据：金币与等级（负值表示未知，HUD 显示 --） */
    void UpdateProgressHUD(int64 Gold, int32 Level);

    // 轻提示 / 加载
    void ShowToast(const FText& Message, float Duration = 2.0f, const FLinearColor& Color = FLinearColor::White);
    void ShowLoading(const FText& Message);
    void HideLoading();

protected:
    /** 取或创建路由界面（已 AddToViewport） */
    UUserWidget* EnsureRouteWidget(FName Route);
    APlayerController* GetPlayerController() const;
    UWorld* ResolveWorld() const;

private:
    void ShowMainMenuInternal();

    UPROPERTY()
    TMap<FName, TObjectPtr<UUserWidget>> ActiveWidgets;

    UPROPERTY()
    TArray<FName> RouteStack;

    UPROPERTY()
    TMap<FName, TSubclassOf<UUserWidget>> RouteClasses;

    UPROPERTY()
    TObjectPtr<UToastWidget> ToastWidget;

    EUIInputMode CurrentInputMode = EUIInputMode::GameOnly;
    int32 NextZOrder = 10;
    bool bMainMenuRetryScheduled = false;
};
