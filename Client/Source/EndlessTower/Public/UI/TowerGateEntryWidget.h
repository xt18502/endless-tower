#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Network/ItemTypes.h"
#include "TowerGateEntryWidget.generated.h"

class UButton;
class UProgressBar;
class UTextBlock;

// 点“解锁”时把 gate_id + 当前已集碎片数抛给 TowerGateWidget
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnGateUnlockRequested, int32, GateID, int32, CollectedFragments);

// ---------------------------------------------------------------------------
// 塔门列表单条：进度条 + 进度文本 + 解锁按钮。
//
// 编辑器步骤：
//   1. 新建 WBP_TowerGateEntry（父类 TowerGateEntryWidget）；
//   2. 控件命名：GateText / ProgressText / ProgressBar / UnlockButton 必填，
//      UnlockButtonLabel 可选；
//   3. 设给 WBP_TowerGatePanel 的 GateEntryWidgetClass；
//   4. UnlockButton 的 OnClicked 由 C++ 绑定。
// ---------------------------------------------------------------------------
UCLASS()
class ENDLESSTOWER_API UTowerGateEntryWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    void Setup(const FTowerGateStatus& Gate);

    UPROPERTY(BlueprintAssignable, Category = "TowerGate")
    FOnGateUnlockRequested OnUnlockRequested;

protected:
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> GateText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> ProgressText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UProgressBar> ProgressBar;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> UnlockButton;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> UnlockButtonLabel;

    UFUNCTION()
    void HandleUnlockClicked();

private:
    int32 GateID = 0;
    int32 CollectedFragments = 0;
    bool bUnlocked = false;
};
