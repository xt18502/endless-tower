#include "UI/MailboxWidget.h"

#include "Components/Button.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "EndlessTowerGameInstance.h"
#include "Managers/NetworkManager.h"
#include "UI/InventoryWidget.h"
#include "UI/MailEntryWidget.h"
#include "UI/UIDataFormat.h"

void UMailboxWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (RefreshButton)
    {
        RefreshButton->OnClicked.AddDynamic(this, &UMailboxWidget::HandleRefreshClicked);
    }
    if (ClaimAllButton)
    {
        ClaimAllButton->OnClicked.AddDynamic(this, &UMailboxWidget::HandleClaimAllClicked);
    }

    RefreshMailbox();
}

void UMailboxWidget::HandleRefreshClicked()
{
    RefreshMailbox();
}

void UMailboxWidget::HandleClaimAllClicked()
{
    // 空 mail_id = 一键领取全部可领
    ClaimMailInternal(FString());
}

void UMailboxWidget::ClaimAll()
{
    ClaimMailInternal(FString());
}

void UMailboxWidget::HandleMailClaimRequested(const FString& MailID)
{
    ClaimMailInternal(MailID);
}

void UMailboxWidget::SetInventoryWidget(UInventoryWidget* InInventoryWidget)
{
    InventoryPanel = InInventoryWidget;
}

void UMailboxWidget::RefreshMailbox()
{
    ClearEntries();

    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* Network = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!Network || !Network->IsConnected())
    {
        SetStatus(FText::FromString(TEXT("未连接服务器，无法加载邮件")));
        return;
    }

    if (!MailEntryWidgetClass)
    {
        SetStatus(FText::FromString(TEXT("未设置 MailEntryWidgetClass：请在 WBP_MailboxPanel 里指定邮件条目控件")));
        return;
    }

    SetStatus(FText::FromString(TEXT("加载中…")));

    const int32 Serial = ++RequestSerial;
    TWeakObjectPtr<UMailboxWidget> WeakThis(this);
    Network->GetMailbox(GameInstance->GetPlayerSteamID(), 0, PageSize, false,
        [WeakThis, Serial](const FNetworkResult& Result, const FMailboxPage& Page)
        {
            if (!WeakThis.IsValid() || WeakThis->RequestSerial != Serial)
            {
                return;
            }
            WeakThis->ApplyMailbox(Result, Page);
        });
}

void UMailboxWidget::ApplyMailbox(const FNetworkResult& Result, const FMailboxPage& Page)
{
    ClearEntries();

    if (!Result.IsOk())
    {
        SetStatus(TowerUI::FormatError(TEXT("邮件加载失败"), Result));
        return;
    }

    if (Page.Mails.Num() == 0)
    {
        SetStatus(FText::FromString(TEXT("暂无邮件")));
        return;
    }

    SetStatus(FText::FromString(FString::Printf(TEXT("共 %u 封"), Page.Total > 0 ? Page.Total : static_cast<uint32>(Page.Mails.Num()))));

    for (int32 Index = 0; Index < Page.Mails.Num(); ++Index)
    {
        UMailEntryWidget* Entry = CreateWidget<UMailEntryWidget>(GetOwningPlayer(), MailEntryWidgetClass);
        if (!Entry)
        {
            continue;
        }

        Entry->Setup(Page.Mails[Index]);
        Entry->OnClaimRequested.AddDynamic(this, &UMailboxWidget::HandleMailClaimRequested);
        MailList->AddChild(Entry);
    }
}

void UMailboxWidget::ClaimMailInternal(const FString& MailID)
{
    if (bClaiming)
    {
        return;
    }

    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* Network = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!Network || !Network->IsConnected())
    {
        SetStatus(FText::FromString(TEXT("未连接服务器，无法领取")));
        return;
    }

    bClaiming = true;
    SetButtonsEnabled(false);
    SetStatus(FText::FromString(MailID.IsEmpty() ? TEXT("正在一键领取…") : TEXT("正在领取…")));

    TWeakObjectPtr<UMailboxWidget> WeakThis(this);
    // 幂等键留空，由 NetworkManager 生成，重复点击不会重复发放
    Network->ClaimMail(GameInstance->GetPlayerSteamID(), MailID, FString(),
        [WeakThis](const FNetworkResult& Result, const FMailClaimResult& Claim)
        {
            if (!WeakThis.IsValid())
            {
                return;
            }
            WeakThis->OnClaimFinished(Result, Claim);
        });
}

void UMailboxWidget::OnClaimFinished(const FNetworkResult& Result, const FMailClaimResult& Claim)
{
    bClaiming = false;
    SetButtonsEnabled(true);

    if (!Result.IsOk())
    {
        // 服务端错误码原样展示，不做二次翻译
        SetStatus(TowerUI::FormatError(TEXT("领取失败"), Result));
        return;
    }

    if (Claim.bReplayed)
    {
        SetStatus(FText::FromString(TEXT("重复请求：服务端未重复发放（本次无新增道具）")));
    }
    else
    {
        SetStatus(FText::FromString(FString::Printf(TEXT("领取成功：%u 件"), Claim.TotalItemCount)));
    }

    // 领取后刷新邮件列表与背包当前页签
    RefreshMailbox();
    if (InventoryPanel)
    {
        InventoryPanel->RefreshCurrentTab();
    }
}

void UMailboxWidget::ClearEntries()
{
    if (MailList)
    {
        MailList->ClearChildren();
    }
}

void UMailboxWidget::SetStatus(const FText& Text)
{
    if (StatusText)
    {
        StatusText->SetText(Text);
    }
}

void UMailboxWidget::SetButtonsEnabled(bool bEnabled)
{
    if (RefreshButton)
    {
        RefreshButton->SetIsEnabled(bEnabled);
    }
    if (ClaimAllButton)
    {
        ClaimAllButton->SetIsEnabled(bEnabled);
    }
}
