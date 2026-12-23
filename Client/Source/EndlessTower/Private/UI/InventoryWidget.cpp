#include "UI/InventoryWidget.h"

#include "Components/Button.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "EndlessTowerGameInstance.h"
#include "Managers/NetworkManager.h"
#include "UI/CosmeticSetEntryWidget.h"
#include "UI/CosmeticViewModel.h"
#include "UI/InventoryEntryWidget.h"
#include "UI/UIDataFormat.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

// 外观页的两个回包共用一份状态：Pending 归零说明目录 + 库存都到了，才允许改界面。
// 状态只活在一次请求里（切页/重发后旧状态随 lambda 一起丢弃），因此不放进 UInventoryWidget 成员。
namespace
{
    struct FCosmeticFetchState
    {
        FNetworkResult CatalogResult;
        FCosmeticCatalog Catalog;
        FNetworkResult InventoryResult;
        FCosmeticInventoryPage Inventory;
        int32 Pending = 2;
    };

    CosmeticViewModel::EOwnership ToViewOwnership(ECosmeticState State)
    {
        switch (State)
        {
        case ECosmeticState::Owned:
            return CosmeticViewModel::EOwnership::Owned;
        case ECosmeticState::Revoked:
            return CosmeticViewModel::EOwnership::Revoked;
        default:
            // UNSPECIFIED 按未拥有显示：宁可显示未拥有，也不把未知状态说成已拥有
            return CosmeticViewModel::EOwnership::NotOwned;
        }
    }

    FString BuildCosmeticStatusText(const CosmeticViewModel::FSnapshot& Snapshot)
    {
        if (Snapshot.CatalogEntryCount == 0)
        {
            if (Snapshot.UnlistedCount == 0)
            {
                return FString::Printf(TEXT("外观目录为空（content_version=%u），库存也为空"),
                    Snapshot.CatalogVersion);
            }
            return FString::Printf(TEXT("外观目录为空（content_version=%u）：%u 条库存无法对应目录条目"),
                Snapshot.CatalogVersion, Snapshot.UnlistedCount);
        }

        FString Text;
        if (Snapshot.InventoryItemCount == 0)
        {
            Text = FString::Printf(TEXT("外观：库存为空（未拥有任何外观）· 目录 %u 套 / %u 条，全部未拥有"),
                Snapshot.CatalogSetCount, Snapshot.CatalogEntryCount);
        }
        else
        {
            Text = FString::Printf(TEXT("外观：目录 %u 套 / %u 条 · 已拥有 %u · 已撤销 %u · 未拥有 %u"),
                Snapshot.CatalogSetCount, Snapshot.CatalogEntryCount,
                Snapshot.OwnedCount, Snapshot.RevokedCount, Snapshot.NotOwnedCount);
            if (Snapshot.UnlistedCount > 0)
            {
                Text += FString::Printf(TEXT(" · 目录未登记 %u 条（已拥有 %u / 已撤销 %u）"),
                    Snapshot.UnlistedCount, Snapshot.UnlistedOwnedCount, Snapshot.UnlistedRevokedCount);
            }
        }

        if (Snapshot.bInventoryTruncated)
        {
            Text += FString::Printf(TEXT("（库存仅显示前 %u 条）"), Snapshot.InventoryItemCount);
        }
        return Text;
    }
}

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
    RequestCurrentTab();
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
        RequestCosmeticTab();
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

void UInventoryWidget::RequestCosmeticTab()
{
    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* Network = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!Network || !Network->IsConnected())
    {
        SetStatus(FText::FromString(TEXT("未连接服务器，无法加载外观")));
        return;
    }

    if (!CosmeticSetWidgetClass)
    {
        SetStatus(FText::FromString(TEXT("未设置 CosmeticSetWidgetClass：请在 WBP_InventoryPanel 里指定外观套装控件")));
        return;
    }

    SetStatus(FText::FromString(TEXT("外观加载中…")));

    const int32 Serial = ++RequestSerial;
    const uint64 SteamID = GameInstance->GetPlayerSteamID();
    std::shared_ptr<FCosmeticFetchState> State = std::make_shared<FCosmeticFetchState>();
    TWeakObjectPtr<UInventoryWidget> WeakThis(this);

    // ContentVersion=0 表示按服务端当前版本取；客户端不写死版本号，避免目录升版后拿不到
    Network->GetCosmeticCatalog(0,
        [WeakThis, Serial, State](const FNetworkResult& Result, const FCosmeticCatalog& Catalog)
        {
            if (!WeakThis.IsValid() || WeakThis->RequestSerial != Serial)
            {
                return;
            }
            State->CatalogResult = Result;
            State->Catalog = Catalog;
            if (--State->Pending == 0)
            {
                WeakThis->ApplyCosmetic(State->CatalogResult, State->Catalog,
                    State->InventoryResult, State->Inventory);
            }
        });

    Network->GetCosmeticInventory(SteamID, 0, PageSize,
        [WeakThis, Serial, State](const FNetworkResult& Result, const FCosmeticInventoryPage& Page)
        {
            if (!WeakThis.IsValid() || WeakThis->RequestSerial != Serial)
            {
                return;
            }
            State->InventoryResult = Result;
            State->Inventory = Page;
            if (--State->Pending == 0)
            {
                WeakThis->ApplyCosmetic(State->CatalogResult, State->Catalog,
                    State->InventoryResult, State->Inventory);
            }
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

void UInventoryWidget::ApplyCosmetic(const FNetworkResult& CatalogResult, const FCosmeticCatalog& Catalog,
    const FNetworkResult& InventoryResult, const FCosmeticInventoryPage& Inventory)
{
    // 任一接口失败都不渲染：只显示错误码，避免把“状态未知”画成“未拥有”
    if (!CatalogResult.IsOk())
    {
        SetStatus(CatalogResult.ErrorCode == NetworkError::ServiceUnimplemented
            ? TowerUI::FormatError(TEXT("外观：未开放"), CatalogResult)
            : TowerUI::FormatError(TEXT("外观目录加载失败"), CatalogResult));
        return;
    }

    if (!InventoryResult.IsOk())
    {
        SetStatus(InventoryResult.ErrorCode == NetworkError::ServiceUnimplemented
            ? TowerUI::FormatError(TEXT("外观：未开放"), InventoryResult)
            : TowerUI::FormatError(TEXT("外观库存加载失败"), InventoryResult));
        return;
    }

    std::vector<CosmeticViewModel::FCatalogItem> CatalogItems;
    CatalogItems.reserve(static_cast<size_t>(Catalog.Entries.Num()));
    for (const FCosmeticCatalogEntry& Entry : Catalog.Entries)
    {
        CosmeticViewModel::FCatalogItem Item;
        Item.CosmeticId = TCHAR_TO_UTF8(*Entry.CosmeticID);
        Item.SetId = TCHAR_TO_UTF8(*Entry.SetID);
        Item.Rarity = Entry.Rarity;
        CatalogItems.push_back(std::move(Item));
    }

    std::vector<CosmeticViewModel::FInventoryItem> InventoryItems;
    InventoryItems.reserve(static_cast<size_t>(Inventory.Items.Num()));
    for (const FCosmeticItem& Item : Inventory.Items)
    {
        CosmeticViewModel::FInventoryItem ViewItem;
        ViewItem.CosmeticId = TCHAR_TO_UTF8(*Item.CosmeticID);
        ViewItem.Ownership = ToViewOwnership(Item.State);
        InventoryItems.push_back(std::move(ViewItem));
    }

    const CosmeticViewModel::FSnapshot Snapshot =
        CosmeticViewModel::Build(CatalogItems, Catalog.ContentVersion, InventoryItems, Inventory.Total);

    ClearEntries();

    for (const CosmeticViewModel::FSet& Set : Snapshot.Sets)
    {
        UCosmeticSetEntryWidget* Entry =
            CreateWidget<UCosmeticSetEntryWidget>(GetOwningPlayer(), CosmeticSetWidgetClass);
        if (!Entry)
        {
            continue;
        }

        TArray<FCosmeticPartView> Parts;
        Parts.Reserve(static_cast<int32>(Set.Parts.size()));
        for (const CosmeticViewModel::FPart& Part : Set.Parts)
        {
            FCosmeticPartView View;
            View.CosmeticID = UTF8_TO_TCHAR(Part.CosmeticId.c_str());
            View.Rarity = Part.Rarity;
            View.bCatalogued = Set.bCatalogued;
            switch (Part.Ownership)
            {
            case CosmeticViewModel::EOwnership::Owned:
                View.State = ECosmeticState::Owned;
                break;
            case CosmeticViewModel::EOwnership::Revoked:
                View.State = ECosmeticState::Revoked;
                break;
            default:
                View.State = ECosmeticState::Unspecified;
                break;
            }
            Parts.Add(MoveTemp(View));
        }

        Entry->SetupFromSet(UTF8_TO_TCHAR(Set.SetId.c_str()), Set.bCatalogued, Parts);
        EntryList->AddChild(Entry);
    }

    SetStatus(FText::FromString(BuildCosmeticStatusText(Snapshot)));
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
