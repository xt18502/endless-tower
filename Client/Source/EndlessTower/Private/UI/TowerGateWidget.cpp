#include "UI/TowerGateWidget.h"

#include "Components/Button.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "EndlessTowerGameInstance.h"
#include "Managers/NetworkManager.h"
#include "UI/TowerGateEntryWidget.h"
#include "UI/UIDataFormat.h"

namespace
{
    // 塔门解锁的三个业务错误码（Server/Common/include/ErrorCode.h）
    constexpr int32 GateShardMismatch = -21;
    constexpr int32 GateAlreadyUnlocked = -22;
    constexpr int32 GateShardInsufficient = -23;
}

void UTowerGateWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (RefreshButton)
    {
        RefreshButton->OnClicked.AddDynamic(this, &UTowerGateWidget::HandleRefreshClicked);
    }

    if (TowerIdText)
    {
        TowerIdText->SetText(FText::FromString(TowerId.IsEmpty() ? TEXT("尚未选择塔") : TowerId));
    }

    RefreshGateStatus();
}

void UTowerGateWidget::SetTowerId(const FString& InTowerId)
{
    TowerId = InTowerId.TrimStartAndEnd();

    if (TowerIdText)
    {
        TowerIdText->SetText(FText::FromString(TowerId.IsEmpty() ? TEXT("尚未选择塔") : TowerId));
    }

    RefreshGateStatus();
}

void UTowerGateWidget::HandleRefreshClicked()
{
    RefreshGateStatus();
}

void UTowerGateWidget::RefreshGateStatus()
{
    ClearEntries();

    if (TowerId.IsEmpty())
    {
        SetStatus(FText::FromString(TEXT("尚未选择塔，无塔门数据")));
        return;
    }

    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* Network = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!Network || !Network->IsConnected())
    {
        SetStatus(FText::FromString(TEXT("未连接服务器，无法加载塔门状态")));
        return;
    }

    if (!GateEntryWidgetClass)
    {
        SetStatus(FText::FromString(TEXT("未设置 GateEntryWidgetClass：请在 WBP_TowerGatePanel 里指定塔门条目控件")));
        return;
    }

    SetStatus(FText::FromString(TEXT("加载中…")));

    const int32 Serial = ++RequestSerial;
    TWeakObjectPtr<UTowerGateWidget> WeakThis(this);
    Network->GetTowerGateStatus(GameInstance->GetPlayerSteamID(), TowerId,
        [WeakThis, Serial](const FNetworkResult& Result, const TArray<FTowerGateStatus>& Gates)
        {
            if (!WeakThis.IsValid() || WeakThis->RequestSerial != Serial)
            {
                return;
            }
            WeakThis->ApplyGateStatus(Result, Gates);
        });
}

void UTowerGateWidget::ApplyGateStatus(const FNetworkResult& Result, const TArray<FTowerGateStatus>& Gates)
{
    ClearEntries();

    if (!Result.IsOk())
    {
        SetStatus(TowerUI::FormatError(TEXT("塔门状态加载失败"), Result));
        return;
    }

    if (Gates.Num() == 0)
    {
        SetStatus(FText::FromString(TEXT("该塔暂无塔门数据")));
        return;
    }

    SetStatus(FText::FromString(FString::Printf(TEXT("共 %d 道塔门"), Gates.Num())));

    for (int32 Index = 0; Index < Gates.Num(); ++Index)
    {
        UTowerGateEntryWidget* Entry = CreateWidget<UTowerGateEntryWidget>(GetOwningPlayer(), GateEntryWidgetClass);
        if (!Entry)
        {
            continue;
        }

        Entry->Setup(Gates[Index]);
        Entry->OnUnlockRequested.AddDynamic(this, &UTowerGateWidget::HandleUnlockRequested);
        GateList->AddChild(Entry);
    }
}

void UTowerGateWidget::HandleUnlockRequested(int32 GateID, int32 CollectedFragments)
{
    if (bUnlocking)
    {
        return;
    }

    UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance());
    UNetworkManager* Network = GameInstance ? GameInstance->GetNetworkManager() : nullptr;
    if (!Network || !Network->IsConnected())
    {
        SetStatus(FText::FromString(TEXT("未连接服务器，无法解锁")));
        return;
    }

    bUnlocking = true;
    if (RefreshButton)
    {
        RefreshButton->SetIsEnabled(false);
    }
    SetStatus(FText::FromString(TEXT("正在提交解锁…")));

    TWeakObjectPtr<UTowerGateWidget> WeakThis(this);
    // 幂等键留空由 NetworkManager 生成；重复提交不会重复扣碎片
    Network->UnlockTowerGate(GameInstance->GetPlayerSteamID(), TowerId,
        static_cast<uint32>(GateID), static_cast<uint32>(CollectedFragments), FString(),
        [WeakThis](const FNetworkResult& Result, const FTowerGateStatus& Gate, bool bReplayed)
        {
            if (!WeakThis.IsValid())
            {
                return;
            }
            WeakThis->OnUnlockFinished(Result, Gate, bReplayed);
        });
}

void UTowerGateWidget::OnUnlockFinished(const FNetworkResult& Result, const FTowerGateStatus& Gate, bool bReplayed)
{
    bUnlocking = false;
    if (RefreshButton)
    {
        RefreshButton->SetIsEnabled(true);
    }

    if (Result.IsOk())
    {
        SetStatus(FText::FromString(bReplayed
            ? TEXT("该塔门此前已解锁（服务端标记为重放，未重复扣碎片）")
            : FString::Printf(TEXT("塔门 %u 已解锁：%u/%u 碎片"), Gate.GateID, Gate.CurrentFragments, Gate.RequiredFragments)));
        RefreshGateStatus();
        return;
    }

    switch (Result.ErrorCode)
    {
    case GateShardMismatch:
        // 本地碎片数与服务端不一致：以服务端为准，重新拉一次状态
        SetStatus(FText::FromString(TEXT("碎片数量与服务端记录不一致，已重新同步塔门状态")));
        RefreshGateStatus();
        return;

    case GateAlreadyUnlocked:
        SetStatus(FText::FromString(TEXT("该塔门已经解锁过")));
        RefreshGateStatus();
        return;

    case GateShardInsufficient:
        SetStatus(FText::FromString(TEXT("碎片不足，无法解锁")));
        return;

    default:
        // 其它错误码（含传输层 -1001…）统一按错误码展示，不改写语义
        SetStatus(TowerUI::FormatError(TEXT("解锁失败"), Result));
        return;
    }
}

void UTowerGateWidget::ClearEntries()
{
    if (GateList)
    {
        GateList->ClearChildren();
    }
}

void UTowerGateWidget::SetStatus(const FText& Text)
{
    if (StatusText)
    {
        StatusText->SetText(Text);
    }
}
