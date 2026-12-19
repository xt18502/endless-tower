#include "Managers/UIManager.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameEngine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

bool UUIManager::Initialize()
{
    UE_LOG(LogTemp, Log, TEXT("UIManager initialized"));
    return true;
}

void UUIManager::Shutdown()
{
    HideAllUI();
    Widgets.Empty();
    UE_LOG(LogTemp, Log, TEXT("UIManager shutdown"));
}

void UUIManager::ShowMainMenu()
{
    // TODO: Create and show main menu widget
    UE_LOG(LogTemp, Log, TEXT("Main menu shown"));
}

void UUIManager::ShowCharacterScreen()
{
    // TODO: Create and show character screen widget
    UE_LOG(LogTemp, Log, TEXT("Character screen shown"));
}

void UUIManager::ShowSkillScreen()
{
    // TODO: Create and show skill screen widget
    UE_LOG(LogTemp, Log, TEXT("Skill screen shown"));
}

void UUIManager::ShowTowerScreen()
{
    // TODO: Create and show tower screen widget
    UE_LOG(LogTemp, Log, TEXT("Tower screen shown"));
}

void UUIManager::ShowTradeScreen()
{
    // TODO: Create and show trade screen widget
    UE_LOG(LogTemp, Log, TEXT("Trade screen shown"));
}

void UUIManager::ShowSeasonScreen()
{
    // TODO: Create and show season screen widget
    UE_LOG(LogTemp, Log, TEXT("Season screen shown"));
}

void UUIManager::ShowSettingsScreen()
{
    // TODO: Create and show settings screen widget
    UE_LOG(LogTemp, Log, TEXT("Settings screen shown"));
}

void UUIManager::ShowLoadingScreen()
{
    // TODO: Create and show loading screen widget
    UE_LOG(LogTemp, Log, TEXT("Loading screen shown"));
}

void UUIManager::HideAllUI()
{
    for (const auto& Pair : Widgets)
    {
        UUserWidget* Widget = Pair.Value;
        if (Widget)
        {
            Widget->RemoveFromParent();
        }
    }
    Widgets.Empty();
    UE_LOG(LogTemp, Log, TEXT("All UI hidden"));
}

void UUIManager::ShowNotification(const FString& Message, float Duration)
{
    // TODO: Create and show notification widget
    UE_LOG(LogTemp, Log, TEXT("Notification: %s"), *Message);
}

void UUIManager::ShowError(const FString& Message, float Duration)
{
    // TODO: Create and show error widget
    UE_LOG(LogTemp, Warning, TEXT("Error: %s"), *Message);
}

void UUIManager::ShowSuccess(const FString& Message, float Duration)
{
    // TODO: Create and show success widget
    UE_LOG(LogTemp, Log, TEXT("Success: %s"), *Message);
}

void UUIManager::UpdateHUD(int32 Floor, int32 Health, int32 Mana, int32 Gold)
{
    // TODO: Update HUD widget
    UE_LOG(LogTemp, Log, TEXT("HUD updated: Floor=%d, Health=%d, Mana=%d, Gold=%d"), Floor, Health, Mana, Gold);
}

void UUIManager::ShowHUD(bool bShow)
{
    // TODO: Show/hide HUD widget
    UE_LOG(LogTemp, Log, TEXT("HUD %s"), bShow ? TEXT("shown") : TEXT("hidden"));
}

UUserWidget* UUIManager::CreateWidgetFromClass(TSubclassOf<UUserWidget> WidgetClass, const FString& WidgetName)
{
    if (!WidgetClass)
    {
        UE_LOG(LogTemp, Warning, TEXT("Widget class not specified for %s"), *WidgetName);
        return nullptr;
    }

    APlayerController* PlayerController = GEngine->GetFirstLocalPlayerController(GWorld);
    if (!PlayerController)
    {
        UE_LOG(LogTemp, Warning, TEXT("No player controller available"));
        return nullptr;
    }

    UUserWidget* Widget = CreateWidget<UUserWidget>(PlayerController, WidgetClass);
    if (Widget)
    {
        Widget->AddToViewport();
        Widgets.Add(WidgetName, Widget);
        UE_LOG(LogTemp, Log, TEXT("Widget created: %s"), *WidgetName);
    }

    return Widget;
}

void UUIManager::RemoveWidget(const FString& WidgetName)
{
    if (Widgets.Contains(WidgetName))
    {
        UUserWidget* Widget = Widgets[WidgetName];
        if (Widget)
        {
            Widget->RemoveFromParent();
        }
        Widgets.Remove(WidgetName);
        UE_LOG(LogTemp, Log, TEXT("Widget removed: %s"), *WidgetName);
    }
}

UUserWidget* UUIManager::GetWidget(const FString& WidgetName) const
{
    return Widgets.Contains(WidgetName) ? Widgets[WidgetName] : nullptr;
}