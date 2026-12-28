// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "TndaEntryMenuWidget.h"
#include "EntryGameMode.h"
#include "TndaMatchTypes.h"
#include "Components/Button.h"
#include "InputCoreTypes.h"

// AddUniqueDynamic／RemoveDynamic 會把函式名稱字串化以查找 UFUNCTION，必須直接寫出函式名，
// 不能透過成員函式指標變數轉傳；以巨集逐顆展開，避免八顆按鈕重複手寫兩段程式。
#define TNDA_ENTRY_BUTTONS(Op) \
	Op(Start) Op(Versus) Op(Challenge) Op(Exit) \
	Op(ChallengeFastHalf) Op(ChallengeIronWall) Op(ChallengeTimedHp) Op(Back)
#define TNDA_BIND_BUTTON(Name) \
	if (Name) { Name->OnClicked.AddUniqueDynamic(this, &ThisClass::Handle##Name##Clicked); \
		Name->OnHovered.AddUniqueDynamic(this, &ThisClass::Handle##Name##Hovered); }
#define TNDA_UNBIND_BUTTON(Name) \
	if (Name) { Name->OnClicked.RemoveDynamic(this, &ThisClass::Handle##Name##Clicked); \
		Name->OnHovered.RemoveDynamic(this, &ThisClass::Handle##Name##Hovered); }

void UTndaEntryMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	// 每個 instance 只訂閱一次（AddUnique）；按鈕不取得焦點，鍵盤由本 Widget 處理。
	TNDA_ENTRY_BUTTONS(TNDA_BIND_BUTTON)
}

bool UTndaEntryMenuWidget::InitializeMenu(AEntryGameMode* Mode)
{
	if (!Mode) { return false; }
	// 八個按鈕都必須存在且不可取得焦點，否則鍵盤事件會被按鈕吃掉。
	for (UButton* Button : GetAllButtons())
	{
		if (!Button || Button->GetIsFocusable()) { return false; }
	}
	Owner = Mode;
	ShowPage(ETndaEntryMenuPage::Main, 0, false);
	return true;
}

void UTndaEntryMenuWidget::ReleaseMenu()
{
	Owner.Reset();
	TNDA_ENTRY_BUTTONS(TNDA_UNBIND_BUTTON)
}

#undef TNDA_UNBIND_BUTTON
#undef TNDA_BIND_BUTTON
#undef TNDA_ENTRY_BUTTONS

TArray<UButton*> UTndaEntryMenuWidget::GetPageButtons(ETndaEntryMenuPage Page) const
{
	if (Page == ETndaEntryMenuPage::Challenge)
	{
		return {ChallengeFastHalf.Get(), ChallengeIronWall.Get(), ChallengeTimedHp.Get(), Back.Get()};
	}
	return {Start.Get(), Versus.Get(), Challenge.Get(), Exit.Get()};
}

TArray<UButton*> UTndaEntryMenuWidget::GetAllButtons() const
{
	TArray<UButton*> Buttons = GetPageButtons(ETndaEntryMenuPage::Main);
	Buttons.Append(GetPageButtons(ETndaEntryMenuPage::Challenge));
	return Buttons;
}

void UTndaEntryMenuWidget::ShowPage(ETndaEntryMenuPage Page, int32 Index, bool bNotify)
{
	CurrentPage = Page;
	// 兩頁按鈕互斥顯示；Collapsed 不佔版面，Title 保持不動。
	for (const ETndaEntryMenuPage Each : {ETndaEntryMenuPage::Main, ETndaEntryMenuPage::Challenge})
	{
		// 區域變數不可命名為 Visibility：會遮蔽 UWidget::Visibility 成員（C4458，專案視為錯誤）。
		const ESlateVisibility PageVisibility = Each == Page ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
		for (UButton* Button : GetPageButtons(Each)) { if (Button) { Button->SetVisibility(PageVisibility); } }
	}
	SelectItem(Index, bNotify);
}

void UTndaEntryMenuWidget::SelectItem(int32 Index, bool bNotify)
{
	const TArray<UButton*> Buttons = GetPageButtons(CurrentPage);
	SelectedIndex = FMath::Clamp(Index, 0, Buttons.Num() - 1);
	for (int32 i = 0; i < Buttons.Num(); ++i)
	{
		if (Buttons[i]) { Buttons[i]->SetBackgroundColor(i == SelectedIndex ? SelectedColor : UnselectedColor); }
	}
	if (bNotify) { if (auto* Mode = Owner.Get()) { Mode->HandleSelectionChanged(); } }
}

void UTndaEntryMenuWidget::ActivateButton(UButton* Button)
{
	AEntryGameMode* Mode = Owner.Get();
	if (!Mode || !Button) { return; }
	// 對戰模式對照表：單人＝預設值；雙人只開 bVersus；挑戰只填 Challenge。
	FTndaMatchRequest Request;
	if (Button == Start) { Mode->HandleMatchRequested(Request); }
	else if (Button == Versus) { Request.bVersus = true; Mode->HandleMatchRequested(Request); }
	else if (Button == Challenge) { ShowPage(ETndaEntryMenuPage::Challenge, 0, true); }
	else if (Button == Exit) { Mode->HandleExitRequested(); }
	else if (Button == ChallengeFastHalf) { Request.Challenge = ETndaChallengeMode::FastTimerHalfHp; Mode->HandleMatchRequested(Request); }
	else if (Button == ChallengeIronWall) { Request.Challenge = ETndaChallengeMode::IronWall; Mode->HandleMatchRequested(Request); }
	else if (Button == ChallengeTimedHp) { Request.Challenge = ETndaChallengeMode::TimedHpBattle; Mode->HandleMatchRequested(Request); }
	// 回主頁時停在〈挑戰關卡〉（主頁索引 2），方便再次進入。
	else if (Button == Back) { ShowPage(ETndaEntryMenuPage::Main, 2, true); }
}

void UTndaEntryMenuWidget::HandleStartClicked() { ActivateButton(Start); }
void UTndaEntryMenuWidget::HandleVersusClicked() { ActivateButton(Versus); }
void UTndaEntryMenuWidget::HandleChallengeClicked() { ActivateButton(Challenge); }
void UTndaEntryMenuWidget::HandleExitClicked() { ActivateButton(Exit); }
void UTndaEntryMenuWidget::HandleChallengeFastHalfClicked() { ActivateButton(ChallengeFastHalf); }
void UTndaEntryMenuWidget::HandleChallengeIronWallClicked() { ActivateButton(ChallengeIronWall); }
void UTndaEntryMenuWidget::HandleChallengeTimedHpClicked() { ActivateButton(ChallengeTimedHp); }
void UTndaEntryMenuWidget::HandleBackClicked() { ActivateButton(Back); }

void UTndaEntryMenuWidget::HoverButton(UButton* Button)
{
	const int32 Index = GetPageButtons(CurrentPage).IndexOfByKey(Button);
	if (Index == INDEX_NONE) { return; }
	SelectItem(Index, true);
	SetKeyboardFocus();
}

void UTndaEntryMenuWidget::HandleStartHovered() { HoverButton(Start); }
void UTndaEntryMenuWidget::HandleVersusHovered() { HoverButton(Versus); }
void UTndaEntryMenuWidget::HandleChallengeHovered() { HoverButton(Challenge); }
void UTndaEntryMenuWidget::HandleExitHovered() { HoverButton(Exit); }
void UTndaEntryMenuWidget::HandleChallengeFastHalfHovered() { HoverButton(ChallengeFastHalf); }
void UTndaEntryMenuWidget::HandleChallengeIronWallHovered() { HoverButton(ChallengeIronWall); }
void UTndaEntryMenuWidget::HandleChallengeTimedHpHovered() { HoverButton(ChallengeTimedHp); }
void UTndaEntryMenuWidget::HandleBackHovered() { HoverButton(Back); }

FReply UTndaEntryMenuWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	const TArray<UButton*> Buttons = GetPageButtons(CurrentPage);
	const int32 Count = Buttons.Num();
	if (Key == EKeys::Up || Key == EKeys::Left)
	{
		SelectItem((SelectedIndex - 1 + Count) % Count, true);
		return FReply::Handled();
	}
	if (Key == EKeys::Down || Key == EKeys::Right || Key == EKeys::Tab)
	{
		SelectItem((SelectedIndex + 1) % Count, true);
		return FReply::Handled();
	}
	if (Key == EKeys::Enter)
	{
		if (Buttons.IsValidIndex(SelectedIndex)) { ActivateButton(Buttons[SelectedIndex]); }
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, Event);
}
