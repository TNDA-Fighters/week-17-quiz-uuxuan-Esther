// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "SystemMessageBox.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "InputCoreTypes.h"

void USystemMessageBox::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ConfirmButton) { ConfirmButton->OnClicked.AddUniqueDynamic(this, &USystemMessageBox::HandleConfirmClicked); }
}

void USystemMessageBox::SetMessage(const FText& Title, const FText& Message)
{
	if (TitleText) { TitleText->SetText(Title); }
	if (MessageText) { MessageText->SetText(Message); }
}

void USystemMessageBox::HandleConfirmClicked()
{
	if (bConfirmationSent) { return; }
	bConfirmationSent = true;
	OnConfirmed.Broadcast(this);
}

FReply USystemMessageBox::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (ConfirmButton) { ConfirmButton->SetKeyboardFocus(); }
	return FReply::Handled();
}

FReply USystemMessageBox::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Tab || Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Left || Key == EKeys::Right)
	{
		if (ConfirmButton) { ConfirmButton->SetKeyboardFocus(); }
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
