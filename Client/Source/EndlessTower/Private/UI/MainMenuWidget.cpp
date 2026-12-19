#include "UI/MainMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EndlessTowerGameInstance.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Managers/UIManager.h"
#include "UI/UIRoutes.h"

void UMainMenuWidget::BuildContent(UCanvasPanel* Root)
{
    UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MenuBox"));
    PlaceOnCanvas(Root, Box, FVector2D(0.5f, 0.45f), FVector2D(0.5f, 0.5f));

    UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
    Title->SetText(FText::FromString(TEXT("无尽之塔")));
    Title->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.4f, 1.0f)));
    Title->SetJustification(ETextJustify::Center);
    if (UVerticalBoxSlot* TitleSlot = Box->AddChildToVerticalBox(Title))
    {
        TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 24.0f));
        TitleSlot->SetHorizontalAlignment(HAlign_Center);
    }

    StartButton = AddMenuButton(Box, TEXT("开始游戏"), TEXT("StartButton"));
    SettingsButton = AddMenuButton(Box, TEXT("设置"), TEXT("SettingsButton"));
    QuitButton = AddMenuButton(Box, TEXT("退出"), TEXT("QuitButton"));

    StartButton->OnClicked.AddDynamic(this, &UMainMenuWidget::HandleStartClicked);
    SettingsButton->OnClicked.AddDynamic(this, &UMainMenuWidget::HandleSettingsClicked);
    QuitButton->OnClicked.AddDynamic(this, &UMainMenuWidget::HandleQuitClicked);

    StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
    StatusText->SetText(FText::FromString(TEXT("点击按钮开始（PIE 可用）")));
    StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.8f, 0.8f, 1.0f)));
    StatusText->SetJustification(ETextJustify::Center);
    if (UVerticalBoxSlot* StatusSlot = Box->AddChildToVerticalBox(StatusText))
    {
        StatusSlot->SetPadding(FMargin(0.0f, 24.0f, 0.0f, 0.0f));
        StatusSlot->SetHorizontalAlignment(HAlign_Center);
    }
}

UButton* UMainMenuWidget::AddMenuButton(UVerticalBox* Box, const FString& Label, FName WidgetName)
{
    UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), WidgetName);

    UTextBlock* ButtonLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), FName(*(WidgetName.ToString() + TEXT("Label"))));
    ButtonLabel->SetText(FText::FromString(Label));
    ButtonLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.05f, 0.05f, 0.05f, 1.0f)));
    ButtonLabel->SetJustification(ETextJustify::Center);
    Button->AddChild(ButtonLabel);

    // 注意：局部变量不能叫 Slot，会遮蔽 UWidget::Slot（UE 5.9 视为错误 C4458）
    if (UVerticalBoxSlot* BoxSlot = Box->AddChildToVerticalBox(Button))
    {
        BoxSlot->SetPadding(FMargin(0.0f, 6.0f));
        BoxSlot->SetHorizontalAlignment(HAlign_Fill);
    }

    return Button;
}

void UMainMenuWidget::SetStatusText(const FText& InText)
{
    if (StatusText)
    {
        StatusText->SetText(InText);
    }
}

void UMainMenuWidget::HandleStartClicked()
{
    UE_LOG(LogTemp, Log, TEXT("[MainMenu] 点击: 开始游戏"));
    SetStatusText(FText::FromString(TEXT("正在进入第 1 层...")));

    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->HideRoute(UIRoutes::MainMenu);
            // ShowHUD 会切到 GameOnly（隐藏鼠标、鼠标视角可用）
            UIManager->ShowHUD(true);
            UIManager->ShowToast(FText::FromString(TEXT("进入第 1 层")), 2.0f);
        }
    }
}

void UMainMenuWidget::HandleSettingsClicked()
{
    UE_LOG(LogTemp, Log, TEXT("[MainMenu] 点击: 设置"));
    SetStatusText(FText::FromString(TEXT("设置界面待实现")));

    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->ShowNotification(TEXT("设置界面待实现"), 2.0f);
        }
    }
}

void UMainMenuWidget::HandleQuitClicked()
{
    UE_LOG(LogTemp, Log, TEXT("[MainMenu] 点击: 退出"));
    SetStatusText(FText::FromString(TEXT("退出中...")));

    UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}
