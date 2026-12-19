#include "Managers/UIManager.h"

#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Settings/EndlessTowerUISettings.h"
#include "TimerManager.h"
#include "UI/HUDWidget.h"
#include "UI/LoadingWidget.h"
#include "UI/MainMenuWidget.h"
#include "UI/ToastWidget.h"

bool UUIManager::Initialize()
{
    RouteClasses.Reset();

    if (const UEndlessTowerUISettings* Settings = GetDefault<UEndlessTowerUISettings>())
    {
        RouteClasses = Settings->WidgetClasses;
    }

    // 兜底：即便配置被清空，也保证四个基础路由指向原生 C++ 类
    if (!RouteClasses.Contains(UIRoutes::MainMenu))
    {
        RouteClasses.Add(UIRoutes::MainMenu, UMainMenuWidget::StaticClass());
    }
    if (!RouteClasses.Contains(UIRoutes::HUD))
    {
        RouteClasses.Add(UIRoutes::HUD, UHUDWidget::StaticClass());
    }
    if (!RouteClasses.Contains(UIRoutes::Toast))
    {
        RouteClasses.Add(UIRoutes::Toast, UToastWidget::StaticClass());
    }
    if (!RouteClasses.Contains(UIRoutes::Loading))
    {
        RouteClasses.Add(UIRoutes::Loading, ULoadingWidget::StaticClass());
    }

    UE_LOG(LogTemp, Log, TEXT("UIManager initialized, routes=%d"), RouteClasses.Num());
    return true;
}

void UUIManager::Shutdown()
{
    HideAllUI();
    ActiveWidgets.Empty();
    RouteClasses.Empty();
    ToastWidget = nullptr;
    bMainMenuRetryScheduled = false;

    UE_LOG(LogTemp, Log, TEXT("UIManager shutdown"));
}

UWorld* UUIManager::ResolveWorld() const
{
    if (const UGameInstance* GameInstance = GetTypedOuter<UGameInstance>())
    {
        return GameInstance->GetWorld();
    }
    return nullptr;
}

APlayerController* UUIManager::GetPlayerController() const
{
    UWorld* World = ResolveWorld();
    return World ? World->GetFirstPlayerController() : nullptr;
}

UUserWidget* UUIManager::EnsureRouteWidget(FName Route)
{
    if (const TObjectPtr<UUserWidget>* Existing = ActiveWidgets.Find(Route))
    {
        if (*Existing)
        {
            return *Existing;
        }
    }

    UWorld* World = ResolveWorld();
    if (!World)
    {
        UE_LOG(LogTemp, Warning, TEXT("UIManager: 世界不可用，无法创建路由 %s"), *Route.ToString());
        return nullptr;
    }

    const TSubclassOf<UUserWidget>* ClassPtr = RouteClasses.Find(Route);
    if (!ClassPtr || !ClassPtr->Get())
    {
        UE_LOG(LogTemp, Warning, TEXT("UIManager: 路由 %s 没有配置 Widget 类"), *Route.ToString());
        return nullptr;
    }

    UUserWidget* Widget = CreateWidget<UUserWidget>(World, *ClassPtr);
    if (!Widget)
    {
        UE_LOG(LogTemp, Warning, TEXT("UIManager: 路由 %s 创建 Widget 失败"), *Route.ToString());
        return nullptr;
    }

    // Toast/Loading 固定高层级，其余按创建顺序递增
    int32 ZOrder = NextZOrder++;
    if (Route == UIRoutes::Toast)
    {
        ZOrder = 1000;
    }
    else if (Route == UIRoutes::Loading)
    {
        ZOrder = 900;
    }

    Widget->AddToViewport(ZOrder);
    ActiveWidgets.Add(Route, Widget);

    if (Route == UIRoutes::HUD)
    {
        // HUD 默认收起，等 ShowHUD(true)
        Widget->SetVisibility(ESlateVisibility::Collapsed);
    }

    if (Route == UIRoutes::Toast)
    {
        ToastWidget = Cast<UToastWidget>(Widget);
    }

    UE_LOG(LogTemp, Log, TEXT("UIManager: 创建路由 %s (ZOrder=%d)"), *Route.ToString(), ZOrder);
    return Widget;
}

UUserWidget* UUIManager::ShowRoute(FName Route, EUIInputMode InputMode)
{
    UUserWidget* Widget = EnsureRouteWidget(Route);
    if (!Widget)
    {
        return nullptr;
    }

    // Toast/Loading 的可见性由各自 Show 方法控制
    if (Route != UIRoutes::Toast && Route != UIRoutes::Loading)
    {
        Widget->SetVisibility(Route == UIRoutes::HUD ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Visible);
    }

    switch (InputMode)
    {
    case EUIInputMode::UIOnly:
        SetInputMode(InputMode, Widget);
        break;
    case EUIInputMode::GameAndUI:
        SetInputMode(InputMode, nullptr);
        break;
    case EUIInputMode::GameOnly:
        SetInputMode(InputMode);
        break;
    }

    return Widget;
}

void UUIManager::HideRoute(FName Route)
{
    if (const TObjectPtr<UUserWidget>* Existing = ActiveWidgets.Find(Route))
    {
        if (*Existing)
        {
            (*Existing)->SetVisibility(ESlateVisibility::Collapsed);
        }
    }

    RouteStack.Remove(Route);
}

void UUIManager::PushRoute(FName Route, EUIInputMode InputMode)
{
    if (!RouteStack.Contains(Route))
    {
        RouteStack.Add(Route);
    }

    ShowRoute(Route, InputMode);
}

bool UUIManager::PopRoute()
{
    if (RouteStack.Num() == 0)
    {
        return false;
    }

    const FName Top = RouteStack.Last();
    RouteStack.Pop();
    HideRoute(Top);

    if (RouteStack.Num() > 0)
    {
        ShowRoute(RouteStack.Last(), EUIInputMode::UIOnly);
    }
    else
    {
        SetInputMode(EUIInputMode::GameOnly);
    }

    return true;
}

UUserWidget* UUIManager::GetRouteWidget(FName Route) const
{
    const TObjectPtr<UUserWidget>* Existing = ActiveWidgets.Find(Route);
    return Existing ? Existing->Get() : nullptr;
}

FName UUIManager::GetTopRoute() const
{
    return RouteStack.Num() > 0 ? RouteStack.Last() : NAME_None;
}

void UUIManager::SetInputMode(EUIInputMode InputMode, UUserWidget* FocusWidget)
{
    APlayerController* PlayerController = GetPlayerController();
    if (!PlayerController)
    {
        // 启动早期可能还没有本地玩家，等下一帧由调用方重试
        UE_LOG(LogTemp, Verbose, TEXT("UIManager: 暂无本地 PlayerController，跳过输入模式切换"));
        return;
    }

    CurrentInputMode = InputMode;

    switch (InputMode)
    {
    case EUIInputMode::UIOnly:
    {
        FInputModeUIOnly Mode;
        if (FocusWidget)
        {
            Mode.SetWidgetToFocus(FocusWidget->TakeWidget());
        }
        PlayerController->SetInputMode(Mode);
        PlayerController->bShowMouseCursor = true;
        break;
    }
    case EUIInputMode::GameAndUI:
    {
        FInputModeGameAndUI Mode;
        if (FocusWidget)
        {
            Mode.SetWidgetToFocus(FocusWidget->TakeWidget());
        }
        PlayerController->SetInputMode(Mode);
        PlayerController->bShowMouseCursor = true;
        break;
    }
    case EUIInputMode::GameOnly:
    default:
        PlayerController->SetInputMode(FInputModeGameOnly());
        PlayerController->bShowMouseCursor = false;
        break;
    }
}

void UUIManager::ShowMainMenu()
{
    if (ShowRoute(UIRoutes::MainMenu, EUIInputMode::UIOnly) != nullptr)
    {
        return;
    }

    // 世界/本地玩家可能还没就绪（GameMode::BeginPlay 早于 UI 初始化）：下一帧重试一次
    if (!bMainMenuRetryScheduled)
    {
        if (UWorld* World = ResolveWorld())
        {
            bMainMenuRetryScheduled = true;
            World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &UUIManager::ShowMainMenuInternal));
            return;
        }
    }

    UE_LOG(LogTemp, Warning, TEXT("UIManager: 主菜单创建失败"));
}

void UUIManager::ShowMainMenuInternal()
{
    bMainMenuRetryScheduled = false;

    if (ShowRoute(UIRoutes::MainMenu, EUIInputMode::UIOnly) == nullptr)
    {
        UE_LOG(LogTemp, Warning, TEXT("UIManager: 主菜单重试仍失败"));
    }
}

void UUIManager::ShowLoadingScreen()
{
    ShowLoading(FText::FromString(TEXT("加载中...")));
}

void UUIManager::ShowLoading(const FText& Message)
{
    UUserWidget* Widget = EnsureRouteWidget(UIRoutes::Loading);
    if (ULoadingWidget* Loading = Cast<ULoadingWidget>(Widget))
    {
        Loading->SetMessage(Message);
        Loading->SetVisibility(ESlateVisibility::HitTestInvisible);
    }
}

void UUIManager::HideLoading()
{
    HideRoute(UIRoutes::Loading);
}

void UUIManager::HideAllUI()
{
    for (const TPair<FName, TObjectPtr<UUserWidget>>& Pair : ActiveWidgets)
    {
        if (Pair.Value)
        {
            Pair.Value->SetVisibility(ESlateVisibility::Collapsed);
        }
    }

    RouteStack.Reset();
    SetInputMode(EUIInputMode::GameOnly);
}

void UUIManager::ShowToast(const FText& Message, float Duration, const FLinearColor& Color)
{
    if (ToastWidget == nullptr)
    {
        EnsureRouteWidget(UIRoutes::Toast);
    }

    if (ToastWidget)
    {
        ToastWidget->ShowMessage(Message, Duration, Color);
    }
}

void UUIManager::ShowNotification(const FString& Message, float Duration)
{
    ShowToast(FText::FromString(Message), Duration, FLinearColor::White);
}

void UUIManager::ShowError(const FString& Message, float Duration)
{
    ShowToast(FText::FromString(Message), Duration, FLinearColor(1.0f, 0.35f, 0.35f, 1.0f));
}

void UUIManager::ShowSuccess(const FString& Message, float Duration)
{
    ShowToast(FText::FromString(Message), Duration, FLinearColor(0.4f, 1.0f, 0.4f, 1.0f));
}

void UUIManager::UpdateHUD(int32 Floor, int32 Health, int32 Mana, int32 Gold)
{
    if (UHUDWidget* HUD = Cast<UHUDWidget>(EnsureRouteWidget(UIRoutes::HUD)))
    {
        HUD->SetStatus(Floor, Health, Mana, Gold);
    }
}

void UUIManager::UpdatePlayerHealthHUD(float Health, float MaxHealth)
{
    if (UHUDWidget* HUD = Cast<UHUDWidget>(EnsureRouteWidget(UIRoutes::HUD)))
    {
        HUD->SetPlayerHealth(Health, MaxHealth);
    }
}

void UUIManager::UpdateDummyHealthHUD(float Health, float MaxHealth)
{
    if (UHUDWidget* HUD = Cast<UHUDWidget>(EnsureRouteWidget(UIRoutes::HUD)))
    {
        HUD->SetDummyHealth(Health, MaxHealth);
    }
}

void UUIManager::UpdateProgressHUD(int64 Gold, int32 Level)
{
    if (UHUDWidget* HUD = Cast<UHUDWidget>(EnsureRouteWidget(UIRoutes::HUD)))
    {
        HUD->SetPlayerProgress(Gold, Level);
    }
}

void UUIManager::ShowHUD(bool bShow)
{
    if (bShow)
    {
        // 进入游戏后接管鼠标视角：GameOnly 会隐藏鼠标并让输入直达角色
        ShowRoute(UIRoutes::HUD, EUIInputMode::GameOnly);
    }
    else
    {
        HideRoute(UIRoutes::HUD);
    }
}
