#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Network/ItemTypes.h"
#include "MailEntryWidget.generated.h"

class UButton;
class UTextBlock;

// 点击“领取”时把 mail_id 抛给 MailboxWidget，由它统一发 8004 ClaimMail
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMailClaimRequested, const FString&, MailID);

// ---------------------------------------------------------------------------
// 邮件列表单条（纯展示 + 一个领取按钮）。
//
// 编辑器步骤：
//   1. 新建 WBP_MailEntry（父类 MailEntryWidget）；
//   2. 控件命名：TitleText / SenderText / ClaimButton 必填，
//      ExpiryText / ClaimButtonLabel 可选（BindWidgetOptional）；
//   3. 设给 WBP_MailboxPanel 的 MailEntryWidgetClass；
//   4. ClaimButton 的 OnClicked 由 C++ 绑定，蓝图不用连。
// ---------------------------------------------------------------------------
UCLASS()
class ENDLESSTOWER_API UMailEntryWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // 已领取/已撤回的邮件按钮置灰；过期时间原样展示
    void Setup(const FMailSummary& Mail);

    UPROPERTY(BlueprintAssignable, Category = "Mail")
    FOnMailClaimRequested OnClaimRequested;

protected:
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> TitleText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> SenderText;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> ExpiryText;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> ClaimButton;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> ClaimButtonLabel;

    UFUNCTION()
    void HandleClaimClicked();

private:
    FString MailID;
    bool bClaimable = false;
};
