// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "TndaEntryMenuWidget.h"
#include "EntryGameMode.h"
#include "Components/Button.h"
#include "InputCoreTypes.h"

void UTndaEntryMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	if (Start)
	{
		Start->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleStartClicked);
		Start->OnHovered.AddUniqueDynamic(this, &ThisClass::HandleStartHovered);
	}
	if (Exit)
	{
		Exit->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleExitClicked);
		Exit->OnHovered.AddUniqueDynamic(this, &ThisClass::HandleExitHovered);
	}
}

bool UTndaEntryMenuWidget::InitializeMenu(AEntryGameMode* Mode)
{
	if (!Mode || !Start || !Exit || Start->GetIsFocusable() || Exit->GetIsFocusable()) { return false; }
	Owner = Mode;
	SelectItem(true, false);
	return true;
}

void UTndaEntryMenuWidget::ReleaseMenu()
{
	Owner.Reset();
	if (Start)
	{
		Start->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartClicked);
		Start->OnHovered.RemoveDynamic(this, &ThisClass::HandleStartHovered);
	}
	if (Exit)
	{
		Exit->OnClicked.RemoveDynamic(this, &ThisClass::HandleExitClicked);
		Exit->OnHovered.RemoveDynamic(this, &ThisClass::HandleExitHovered);
	}
}

void UTndaEntryMenuWidget::SelectItem(bool bSelectStart, bool bNotify)
{
	bStartSelected = bSelectStart;
	Start->SetBackgroundColor(bStartSelected ? SelectedColor : UnselectedColor);
	Exit->SetBackgroundColor(bStartSelected ? UnselectedColor : SelectedColor);
	if (bNotify) { if (auto* Mode = Owner.Get()) { Mode->HandleSelectionChanged(); } }
}

void UTndaEntryMenuWidget::HandleStartClicked()
{
	if (auto* Mode = Owner.Get()) { Mode->HandleStartRequested(); }
}

void UTndaEntryMenuWidget::HandleExitClicked()
{
	if (auto* Mode = Owner.Get()) { Mode->HandleExitRequested(); }
}

void UTndaEntryMenuWidget::HandleStartHovered()
{
	SelectItem(true, true);
	SetKeyboardFocus();
}

void UTndaEntryMenuWidget::HandleExitHovered()
{
	SelectItem(false, true);
	SetKeyboardFocus();
}

FReply UTndaEntryMenuWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Tab)
	{
		SelectItem(!bStartSelected, true);
		return FReply::Handled();
	}
	if (Key == EKeys::Enter)
	{
		if (bStartSelected) { HandleStartClicked(); }
		else { HandleExitClicked(); }
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, Event);
}
