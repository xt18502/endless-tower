#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Network/NetworkTypes.h"
#include "Network/ItemTypes.h"
#include "InventoryWidget.generated.h"

class UButton;
class UScrollBox;
class UTextBlock;
class UInventoryEntryWidget;

// ---------------------------------------------------------------------------
// 背包面板：塔之石 / 消耗品 / 材料 / 外观 四个页签，数据全部来自 8004 GetInventory。
// 外观页在 8006 CosmeticService 接入前只显示“未开放”，不会调用任何接口、也不会造条目。
//
// 状态表现：
//   - 加载中：StatusText 显示“加载中…”
//   - 空列表：StatusText 显示“暂无道具”，列表清空
//   - 请求失败：StatusText 显示“背包加载失败（错误码 N）：…”，列表清空
//   - 切页/重复请求：按 RequestSerial 丢弃过期回包，避免慢响应覆盖当前页签
//
// 编辑器步骤（没有 .uasset 就无法自动完成，必须手工连）：
//   1. 新建 WBP_InventoryEntry（父类 InventoryEntryWidget），放 ItemNameText / QuantityText /
//      可选 DetailText 三个 TextBlock；
//   2. 新建 WBP_InventoryPanel（父类 InventoryWidget），结构：
//        顶部 4 个 Button：TowerStoneTabButton / ConsumableTabButton / MaterialTabButton / CosmeticTabButton
//        中部 ScrollBox：EntryList（Vertical Box，条目自行加间距）
//        底部 TextBlock：StatusText
//   3. 在 WBP_InventoryPanel 的 Class Defaults 里把 EntryWidgetClass 指到 WBP_InventoryEntry，
//      PageSize 默认 50（与服务端单页上限一致即可）；
//   4. 四个 Button 的 OnClicked 不需要在蓝图里连，C++ 在 NativeConstruct 里已绑定。
// ---------------------------------------------------------------------------
UCLASS()
class ENDLESSTOWER_API UInventoryWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "Inventory")
    void ShowTowerStoneTab();

    UFUNCTION(BlueprintCallable, Category = "Inventory")
    void ShowConsumableTab();

    UFUNCTION(BlueprintCallable, Category = "Inventory")
    void ShowMaterialTab();

    // 外观页：8006 未接入，只显示“未开放”
    UFUNCTION(BlueprintCallable, Category = "Inventory")
    void ShowCosmeticTab();

    // 重新拉取当前页签（邮件领取成功后由 MailboxWidget 调用）
    UFUNCTION(BlueprintCallable, Category = "Inventory")
    void RefreshCurrentTab();

protected:
    virtual void NativeConstruct() override;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> TowerStoneTabButton;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> ConsumableTabButton;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> MaterialTabButton;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> CosmeticTabButton;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UScrollBox> EntryList;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> StatusText;

    // 条目控件类：编辑器里指向 WBP_InventoryEntry，未指定时只提示、不伪造条目
    UPROPERTY(EditDefaultsOnly, Category = "Inventory")
    TSubclassOf<UInventoryEntryWidget> EntryWidgetClass;

    UPROPERTY(EditDefaultsOnly, Category = "Inventory", meta = (ClampMin = "1"))
    int32 PageSize = 50;

    UFUNCTION()
    void HandleTowerStoneClicked();

    UFUNCTION()
    void HandleConsumableClicked();

    UFUNCTION()
    void HandleMaterialClicked();

    UFUNCTION()
    void HandleCosmeticClicked();

private:
    void SelectTab(EInventoryTab Tab);
    void RequestCurrentTab();
    void ApplyPage(const FNetworkResult& Result, const FInventoryPage& Page);
    void ClearEntries();
    void SetStatus(const FText& Text);

    EInventoryTab CurrentTab = EInventoryTab::TowerStone;
    bool bCosmeticTab = false;
    // 每次请求自增：回包序号不一致说明页签已切走或已重新请求，直接丢弃
    int32 RequestSerial = 0;
};
