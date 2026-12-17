#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "UIManager.generated.h"

class UUserWidget;

UCLASS()
class ENDLESSTOWER_API UUIManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // UI management
    void ShowMainMenu();
    void ShowCharacterScreen();
    void ShowSkillScreen();
    void ShowTowerScreen();
    void ShowTradeScreen();
    void ShowSeasonScreen();
    void ShowSettingsScreen();
    void ShowLoadingScreen();
    void HideAllUI();

    // Notifications
    void ShowNotification(const FString& Message, float Duration = 3.0f);
    void ShowError(const FString& Message, float Duration = 5.0f);
    void ShowSuccess(const FString& Message, float Duration = 3.0f);

    // HUD
    void UpdateHUD(int32 Floor, int32 Health, int32 Mana, int32 Gold);
    void ShowHUD(bool bShow);

protected:
    // UI widgets
    TMap<FString, UUserWidget*> Widgets;

    // Helper functions
    UUserWidget* CreateWidgetFromClass(TSubclassOf<UUserWidget> WidgetClass, const FString& WidgetName);
    void RemoveWidget(const FString& WidgetName);
    UUserWidget* GetWidget(const FString& WidgetName) const;
};
