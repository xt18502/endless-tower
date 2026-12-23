#include "UI/MailEntryWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "UI/UIDataFormat.h"

void UMailEntryWidget::Setup(const FMailSummary& Mail)
{
    MailID = Mail.MailID;
    bClaimable = !Mail.bClaimed && !Mail.bRevoked;

    if (TitleText)
    {
        // 标题与发件人都用服务端下发的文本，客户端不拼文案
        TitleText->SetText(FText::FromString(Mail.Title.IsEmpty() ? TEXT("（无标题）") : Mail.Title));
    }

    if (SenderText)
    {
        SenderText->SetText(FText::FromString(Mail.Sender));
    }

    if (ExpiryText)
    {
        ExpiryText->SetText(TowerUI::FormatExpiry(Mail.ExpiresAt));
    }

    if (ClaimButton)
    {
        ClaimButton->SetIsEnabled(bClaimable);
    }

    if (ClaimButtonLabel)
    {
        if (Mail.bClaimed)
        {
            ClaimButtonLabel->SetText(FText::FromString(TEXT("已领取")));
        }
        else if (Mail.bRevoked)
        {
            ClaimButtonLabel->SetText(FText::FromString(TEXT("已撤回")));
        }
        else
        {
            ClaimButtonLabel->SetText(FText::FromString(TEXT("领取")));
        }
    }
}

void UMailEntryWidget::HandleClaimClicked()
{
    if (!bClaimable || MailID.IsEmpty())
    {
        return;
    }

    OnClaimRequested.Broadcast(MailID);
}
