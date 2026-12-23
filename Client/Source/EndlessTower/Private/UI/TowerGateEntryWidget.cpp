#include "UI/TowerGateEntryWidget.h"

#include "Components/Button.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"

void UTowerGateEntryWidget::Setup(const FTowerGateStatus& Gate)
{
    GateID = static_cast<int32>(Gate.GateID);
    CollectedFragments = static_cast<int32>(Gate.CurrentFragments);
    bUnlocked = Gate.bUnlocked;

    if (GateText)
    {
        GateText->SetText(FText::FromString(FString::Printf(TEXT("塔门 %u"), Gate.GateID)));
    }

    if (ProgressText)
    {
        ProgressText->SetText(FText::FromString(FString::Printf(TEXT("%u / %u 碎片"),
            Gate.CurrentFragments, Gate.RequiredFragments)));
    }

    if (ProgressBar)
    {
        const float Percent = Gate.RequiredFragments > 0
            ? FMath::Clamp(static_cast<float>(Gate.CurrentFragments) / static_cast<float>(Gate.RequiredFragments), 0.f, 1.f)
            : (Gate.bUnlocked ? 1.f : 0.f);
        ProgressBar->SetPercent(Percent);
    }

    if (UnlockButton)
    {
        // 未解锁才可点；碎片是否够由服务端判定（-21/-22/-23 会回传并在面板提示）
        UnlockButton->SetIsEnabled(!Gate.bUnlocked);
    }

    if (UnlockButtonLabel)
    {
        UnlockButtonLabel->SetText(FText::FromString(Gate.bUnlocked ? TEXT("已解锁") : TEXT("解锁")));
    }
}

void UTowerGateEntryWidget::HandleUnlockClicked()
{
    if (bUnlocked || GateID <= 0)
    {
        return;
    }

    OnUnlockRequested.Broadcast(GateID, CollectedFragments);
}
