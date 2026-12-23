#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Network/NetworkTypes.h"
#include "Network/ItemTypes.h"
#include "TowerGateWidget.generated.h"

class UButton;
class UScrollBox;
class UTextBlock;
class UTowerGateEntryWidget;

// ---------------------------------------------------------------------------
// 塔门面板：GetTowerGateStatus 展示进度，UnlockTowerGate 提交碎片并解锁。
// 错误码处理（服务端原文透传，界面只做文案区分）：
//   -21 GATE_SHARD_MISMATCH      碎片数与服务端记录不一致 → 提示并重新拉状态
//   -22 GATE_ALREADY_UNLOCKED    已解锁 → 提示并重新拉状态
//   -23 GATE_SHARD_INSUFFICIENT  碎片不足 → 提示，不改变本地显示
//     其它错误码 → 统一按“解锁失败（错误码 N）”展示
//
// 编辑器步骤：
//   1. 新建 WBP_TowerGateEntry（父类 TowerGateEntryWidget），控件名见其头文件；
//   2. 新建 WBP_TowerGatePanel（父类 TowerGateWidget），控件：
//        GateList（ScrollBox）/ StatusText（TextBlock）/ RefreshButton（Button）
//        TowerIdText（TextBlock，可选，显示当前塔 id）
//   3. Class Defaults：GateEntryWidgetClass 指向 WBP_TowerGateEntry；
//   4. 进塔流程里调用 SetTowerId(TowerId)（例如 GameMode 的 SetCurrentTowerId 之后），
//      面板会自动拉一次塔门状态；未设置时只显示“尚未选择塔”，不发请求。
// ---------------------------------------------------------------------------
UCLASS()
class ENDLESSTOWER_API UTowerGateWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // 设置当前塔 id 并立即刷新塔门状态
    UFUNCTION(BlueprintCallable, Category = "TowerGate")
    void SetTowerId(const FString& InTowerId);

    UFUNCTION(BlueprintCallable, Category = "TowerGate")
    void RefreshGateStatus();

protected:
    virtual void NativeConstruct() override;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UScrollBox> GateList;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> StatusText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> RefreshButton;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> TowerIdText;

    UPROPERTY(EditDefaultsOnly, Category = "TowerGate")
    TSubclassOf<UTowerGateEntryWidget> GateEntryWidgetClass;

    UFUNCTION()
    void HandleRefreshClicked();

    UFUNCTION()
    void HandleUnlockRequested(int32 GateID, int32 CollectedFragments);

private:
    void ClearEntries();
    void SetStatus(const FText& Text);
    void ApplyGateStatus(const FNetworkResult& Result, const TArray<FTowerGateStatus>& Gates);
    void OnUnlockFinished(const FNetworkResult& Result, const FTowerGateStatus& Gate, bool bReplayed);

    FString TowerId;
    int32 RequestSerial = 0;
    bool bUnlocking = false;
};
