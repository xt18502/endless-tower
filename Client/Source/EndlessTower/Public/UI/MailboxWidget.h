#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Network/NetworkTypes.h"
#include "Network/ItemTypes.h"
#include "MailboxWidget.generated.h"

class UButton;
class UScrollBox;
class UTextBlock;
class UMailEntryWidget;
class UInventoryWidget;

// ---------------------------------------------------------------------------
// 邮件面板：列表（GetMailbox）、单封领取 / 一键领取（ClaimMail）。
// 领取成功后刷新邮件列表，并让关联的背包面板重新拉当前页签；失败按 error_code 提示。
//
// 编辑器步骤：
//   1. 新建 WBP_MailEntry（父类 MailEntryWidget），控件命名见 MailEntryWidget.h；
//   2. 新建 WBP_MailboxPanel（父类 MailboxWidget），控件：
//        MailList（ScrollBox）/ StatusText（TextBlock）
//        RefreshButton / ClaimAllButton（Button）
//   3. Class Defaults：MailEntryWidgetClass 指向 WBP_MailEntry；
//   4. 若同一界面有背包面板，把 InventoryPanel 属性指过去（蓝图里 Details 面板直接选控件），
//      这样领取成功后背包会自动刷新；不指也不影响邮件本身。
// ---------------------------------------------------------------------------
UCLASS()
class ENDLESSTOWER_API UMailboxWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "Mail")
    void RefreshMailbox();

    // 一键领取全部可领邮件（mail_id 留空）
    UFUNCTION(BlueprintCallable, Category = "Mail")
    void ClaimAll();

    // 领取成功后用于刷新背包；为空则只刷新邮件
    UFUNCTION(BlueprintCallable, Category = "Mail")
    void SetInventoryWidget(UInventoryWidget* InInventoryWidget);

protected:
    virtual void NativeConstruct() override;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UScrollBox> MailList;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> StatusText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> RefreshButton;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> ClaimAllButton;

    UPROPERTY(EditDefaultsOnly, Category = "Mail")
    TSubclassOf<UMailEntryWidget> MailEntryWidgetClass;

    UPROPERTY(EditInstanceOnly, Category = "Mail")
    TObjectPtr<UInventoryWidget> InventoryPanel;

    UPROPERTY(EditDefaultsOnly, Category = "Mail", meta = (ClampMin = "1"))
    int32 PageSize = 20;

    UFUNCTION()
    void HandleRefreshClicked();

    UFUNCTION()
    void HandleClaimAllClicked();

    UFUNCTION()
    void HandleMailClaimRequested(const FString& MailID);

private:
    void ClearEntries();
    void SetStatus(const FText& Text);
    void SetButtonsEnabled(bool bEnabled);
    void ApplyMailbox(const FNetworkResult& Result, const FMailboxPage& Page);
    void ClaimMailInternal(const FString& MailID);
    void OnClaimFinished(const FNetworkResult& Result, const FMailClaimResult& Claim);

    // 列表回包序号：切面板/重复刷新时丢弃过期结果
    int32 RequestSerial = 0;
    bool bClaiming = false;
};
