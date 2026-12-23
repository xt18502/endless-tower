#include "UI/InventoryWidget.h"

#include "Components/Button.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "EndlessTowerGameInstance.h"
#include "Managers/NetworkManager.h"
#include "UI/InventoryEntryWidget.h"
#include "UI/UIDataFormat.h"

void UInventoryWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (TowerStoneTabButton)
    {
        TowerStoneTabButton->OnClicked.AddDynamic(this, &UInventoryWidget::HandleTowerStoneClicked);
    }
    if (ConsumableTabButton)
    {
        ConsumableTabButton->OnClicked.AddDynamic(this, &UInventoryWidget::HandleConsumableClicked);
    }
    if (MaterialTabButton)
    {
        MaterialTabButton->OnClicked.AddDynamic(this, &UInventoryWidget::HandleMaterialClicked);
    }
    if (CosmeticTabButton)
    {
        CosmeticTabButton->OnClicked.AddDynamic(this, &UInventoryWidget::HandleCosmeticClicked);
    }

    ShowTowerStoneTab();
}

void UInventoryWidget::HandleTowerStoneClicked()
{
    ShowTowerStoneTab();
}

void UInventoryWidget::HandleConsumableClicked()
{
    ShowConsumableTab();
}

void UInventoryWidget::HandleMaterialClicked()
{
    ShowMaterialTab();
}

void UInventoryWidget::HandleCosmeticClicked()
{
    ShowCosmeticTab();
}

void UInventoryWidget::ShowTowerStoneTab()
{
    SelectTab(EInventoryTab::TowerStone);
}

void UInventoryWidget::ShowConsumableTab()
{
    SelectTab(EInventoryTab::Consumable);
}

void UInventoryWidget::ShowMaterialTab()
{
    SelectTab(EInventoryTab::Material);
}

void UInventoryWidget::ShowCosmeticTab()
{
    bCosmeticTab = true;
    // 外观页没有数据来源：不请求、不清空历史条目以外的东西，只给明确状态
    ++RequestSerial;
    ClearEntries();
    SetStatus(FText::FromString(TEXT("外观：未开放（8006 CosmeticService 尚未接入）")));
}

void UInventoryWidget::SelectTab(EInventoryTab Tab)
{
    CurrentTab = Tab;
    bCosmeticTab = false;
    RequestCurrentTab();
}

void UInventoryWidget::RefreshCurrentTab()
{
    RequestCurrentTab();
}

void UInventoryWidget::RequestCurrentTab()
{
    ClearEntries();

    if (bCosmeticTab)
    {
        SetStatus(FText::FromString(TEXT("外观：未开放（8006 CosmeticService 尚未接入）")));
        return;
    }

    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* Network = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!Network || !Network->IsConnected())
    {
        SetStatus(FText::FromString(TEXT("未连接服务器，无法加载背包")));
        return;
    }

    if (!EntryWidgetClass)
    {
        SetStatus(FText::FromString(TEXT("未设置 EntryWidgetClass：请在 WBP_InventoryPanel 里指定条目控件")));
        return;
    }

    SetStatus(FText::FromString(TEXT("加载中…")));

    const int32 Serial = ++RequestSerial;
    TWeakObjectPtr<UInventoryWidget> WeakThis(this);
    Network->GetInventory(GameInstance->GetPlayerSteamID(), CurrentTab, 0, PageSize,
        [WeakThis, Serial](const FNetworkResult& Result, const FInventoryPage& Page)
        {
            // 组件可能已销毁或页签已切换：丢弃过期回包
            if (!WeakThis.IsValid() || WeakThis->RequestSerial != Serial)
            {
                return;
            }
            WeakThis->ApplyPage(Result, Page);
        });
}

void UInventoryWidget::ApplyPage(const FNetworkResult& Result, const FInventoryPage& Page)
{
    ClearEntries();

    if (!Result.IsOk())
    {
        SetStatus(TowerUI::FormatError(TEXT("背包加载失败"), Result));
        return;
    }

    if (Page.Stacks.Num() == 0 && Page.Items.Num() == 0)
    {
        SetStatus(FText::FromString(TEXT("暂无道具")));
        return;
    }

    if (Page.Capacity > 0)
    {
        SetStatus(FText::FromString(FString::Printf(TEXT("共 %u 条 · 占用 %u/%u 格"),
            Page.Total, Page.UsedSlots, Page.Capacity)));
    }
    else
    {
        SetStatus(FText::FromString(FString::Printf(TEXT("共 %u 条"), Page.Total > 0 ? Page.Total : static_cast<uint32>(Page.Stacks.Num() + Page.Items.Num()))));
    }

    for (int32 Index = 0; Index < Page.Stacks.Num(); ++Index)
    {
        UInventoryEntryWidget* Entry = CreateWidget<UInventoryEntryWidget>(GetOwningPlayer(), EntryWidgetClass);
        if (!Entry)
        {
            continue;
        }
        Entry->SetupFromStack(Page.Stacks[Index]);
        EntryList->AddChild(Entry);
    }

    for (int32 Index = 0; Index < Page.Items.Num(); ++Index)
    {
        UInventoryEntryWidget* Entry = CreateWidget<UInventoryEntryWidget>(GetOwningPlayer(), EntryWidgetClass);
        if (!Entry)
        {
            continue;
        }
        Entry->SetupFromItem(Page.Items[Index]);
        EntryList->AddChild(Entry);
    }
}

void UInventoryWidget::ClearEntries()
{
    if (EntryList)
    {
        EntryList->ClearChildren();
    }
}

void UInventoryWidget::SetStatus(const FText& Text)
{
    if (StatusText)
    {
        StatusText->SetText(Text);
    }
}
