// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingBattleHUD.h"
#include "FightingGameMode.h"
#include "Engine/World.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/CapsuleComponent.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "FightingCharacter.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInterface.h"

namespace
{
	constexpr float HealthDamageDelaySeconds = 0.3f;
	constexpr float HealthDamageCatchupPerSecond = 1.0f;
}

void UFightingBattleHUD::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (RematchButton) { RematchButton->OnClicked.AddUniqueDynamic(this, &UFightingBattleHUD::HandleRematchClicked); }
	if (MenuButton) { MenuButton->OnClicked.AddUniqueDynamic(this, &UFightingBattleHUD::HandleMenuClicked); }
	if (PauseMenuButton) { PauseMenuButton->OnClicked.AddUniqueDynamic(this, &UFightingBattleHUD::HandlePauseMenuClicked); }
	if (ResumeButton) { ResumeButton->OnClicked.AddUniqueDynamic(this, &UFightingBattleHUD::HandleResumeClicked); }
	if (RematchButton) { RematchButton->OnHovered.AddUniqueDynamic(this, &UFightingBattleHUD::HandleRematchHovered); }
	if (MenuButton) { MenuButton->OnHovered.AddUniqueDynamic(this, &UFightingBattleHUD::HandleMenuHovered); }
	if (PauseMenuButton) { PauseMenuButton->OnHovered.AddUniqueDynamic(this, &UFightingBattleHUD::HandlePauseMenuHovered); }
	if (ResumeButton) { ResumeButton->OnHovered.AddUniqueDynamic(this, &UFightingBattleHUD::HandleResumeHovered); }
	for (UButton* Button : { RematchButton.Get(), MenuButton.Get(), PauseMenuButton.Get(), ResumeButton.Get() })
	{
		if (Button) { MenuButtonStyles.Add(Button, Button->GetStyle()); }
	}
	if (PauseOverlay) { PauseOverlay->SetVisibility(ESlateVisibility::Collapsed); }
}

bool UFightingBattleHUD::SetPauseMenuVisible(bool bVisible)
{
	if (!PauseOverlay || !PauseMenuButton || !ResumeButton) { return false; }
	bPauseMenuVisible = bVisible;
	bPauseActionSent = false;
	PauseOverlay->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	SetVisibility(bVisible || bResultButtonsVisible ? ESlateVisibility::Visible : ESlateVisibility::SelfHitTestInvisible);
	// 保留 Slate 焦點供緊接的堆疊 Push 快照；遮罩、活動按鈕範圍與層憑證阻擋下層操作。
	// NativeTick 會依堆疊的新焦點更新選取，不在顯示階段清除原選取。
	UpdateMenuFocusVisuals();
	return true;
}

void UFightingBattleHUD::GetActiveMenuButtons(UButton*& First, UButton*& Second) const
{
	First = bPauseMenuVisible ? PauseMenuButton.Get() : bResultButtonsVisible ? RematchButton.Get() : nullptr;
	Second = bPauseMenuVisible ? ResumeButton.Get() : bResultButtonsVisible ? MenuButton.Get() : nullptr;
}

void UFightingBattleHUD::FocusMenuButton(UButton* Button) { SelectMenuButton(Button, false); }

void UFightingBattleHUD::SelectMenuButton(UButton* Button, bool bPlaySound)
{
	UButton* First;
	UButton* Second;
	GetActiveMenuButtons(First, Second);
	if (!GetIsEnabled() || !Button || (Button != First && Button != Second) || (bPauseMenuVisible && bPauseActionSent)) { return; }
	SelectedButton = Button;
	Button->SetKeyboardFocus();
	UpdateMenuFocusVisuals();
	// 焦點本身不另播音效，避免 OnHovered 與焦點變更重複發布。
	if (bPlaySound) { OnSelectionChanged.Broadcast(); }
}

void UFightingBattleHUD::UpdateMenuFocusVisuals()
{
	for (const auto& Item : MenuButtonStyles)
	{
		UButton* Button = Item.Key;
		const bool bSelected = SelectedButton == Button;
		FButtonStyle Style = Item.Value;
		const FLinearColor Fill = bSelected ? FLinearColor(1.0f, 0.65f, 0.08f) : FLinearColor(0.055f, 0.075f, 0.11f);
		// Hovered 與 Normal 使用同一選取語意；滑鼠留在舊按鈕時不產生第二個高亮。
		for (FSlateBrush* Brush : { &Style.Normal, &Style.Hovered, &Style.Pressed })
		{
			Brush->TintColor = FSlateColor(Fill);
			Brush->DrawAs = ESlateBrushDrawType::RoundedBox;
			Brush->OutlineSettings.Width = bSelected ? 3.0f : 1.0f;
			Brush->OutlineSettings.Color = FSlateColor(bSelected ? FLinearColor::White : FLinearColor(0.25f, 0.3f, 0.4f));
		}
		Button->SetStyle(Style);
		if (UTextBlock* Label = Cast<UTextBlock>(Button->GetContent()))
		{
			Label->SetColorAndOpacity(FSlateColor(bSelected ? FLinearColor(0.025f, 0.035f, 0.05f) : FLinearColor::White));
		}
	}
}

void UFightingBattleHUD::HandleRematchHovered() { SelectMenuButton(RematchButton, true); }
void UFightingBattleHUD::HandleMenuHovered() { SelectMenuButton(MenuButton, true); }
void UFightingBattleHUD::HandlePauseMenuHovered() { SelectMenuButton(PauseMenuButton, true); }
void UFightingBattleHUD::HandleResumeHovered() { SelectMenuButton(ResumeButton, true); }

void UFightingBattleHUD::HandlePauseMenuClicked()
{
	if (!bPauseMenuVisible || bPauseActionSent) { return; }
	bPauseActionSent = true;
	OnMenuRequested.Broadcast();
}

void UFightingBattleHUD::HandleResumeClicked()
{
	if (!bPauseMenuVisible || bPauseActionSent) { return; }
	bPauseActionSent = true;
	OnResumeRequested.Broadcast();
}

FReply UFightingBattleHUD::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bPauseMenuVisible)
	{
		FocusMenuButton(ResumeButton);
		return FReply::Handled();
	}
	if (bResultButtonsVisible)
	{
		FocusMenuButton(SelectedButton.IsValid() ? SelectedButton.Get() : RematchButton.Get());
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, Event);
}

FReply UFightingBattleHUD::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Escape)
	{
		// 忽略長按重複，避免開啟暫停後同一次按住就立即關閉。
		if (!Event.IsRepeat())
		{
			if (bPauseMenuVisible) { HandleResumeClicked(); }
			else { OnPauseRequested.Broadcast(); }
		}
		return FReply::Handled();
	}
	UButton* First;
	UButton* Second;
	GetActiveMenuButtons(First, Second);
	if (First && Second)
	{
		if (Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Tab)
		{
			SelectMenuButton(SelectedButton == First ? Second : First, true);
			return FReply::Handled();
		}
		if (Key == EKeys::Enter || Key == EKeys::SpaceBar)
		{
			// 在預覽階段消耗按鍵，避免子按鈕再啟動一次；滑鼠仍走 OnClicked。
			if (!Event.IsRepeat())
			{
				if (bPauseMenuVisible)
				{
					if (SelectedButton == First) { HandlePauseMenuClicked(); }
					else { HandleResumeClicked(); }
				}
				else if (SelectedButton == First) { HandleRematchClicked(); }
				else { HandleMenuClicked(); }
			}
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UFightingBattleHUD::HandleMenuClicked()
{
	if (!bPauseMenuVisible && bResultButtonsVisible) { OnMenuRequested.Broadcast(); }
}

void UFightingBattleHUD::HandleRematchClicked()
{
	if (!bPauseMenuVisible && bResultButtonsVisible) { OnRematchRequested.Broadcast(); }
}

void UFightingBattleHUD::ShowHealth(bool bPlayer, int32 Current, int32 Maximum, bool bImmediate)
{
	UProgressBar* HealthBar = bPlayer ? PlayerHealthBar : CpuHealthBar;
	UProgressBar* DamageBar = bPlayer ? PlayerDamageBar : CpuDamageBar;
	FHealthBarAnimationState& State = bPlayer ? PlayerHealthState : CpuHealthState;
	const float Percent = Maximum > 0 ? FMath::Clamp(static_cast<float>(Current) / Maximum, 0.0f, 1.0f) : 0.0f;
	if (HealthBar) { HealthBar->SetPercent(Percent); }

	// 血條回饋（healthbar-feedback）：只有「已初始化、非立即同步、比上次目標低」才算真的被打；
	// 開場、回合重設、挑戰 1 半血同步都是 bImmediate，回血是上升，皆不震動。
	const bool bDecrease = !bImmediate && State.bInitialized && Percent < State.TargetPercent - KINDA_SMALL_NUMBER;
	const bool bLow = IsLowHealth(Percent, LowHealthRatio);
	ApplyLowHealthStyle(HealthBar, State, bLow);
	if (ShouldShakeHealthBar(bDecrease, Percent, LowHealthRatio))
	{
		// 新的受擊從頭再震。
		State.ShakeElapsed = 0.0f;
	}
	else if (bLow && State.ShakeElapsed >= 0.0f)
	{
		// 進入警示後不再震動：立即停止並回到原位（測驗頁門檻 >15% 震動、≤15% 改材質，二擇一）。
		State.ShakeElapsed = -1.0f;
		if (HealthBar) { HealthBar->SetRenderTranslation(FVector2D::ZeroVector); }
		if (DamageBar) { DamageBar->SetRenderTranslation(FVector2D::ZeroVector); }
	}

	if (bImmediate || !State.bInitialized || Percent > State.TargetPercent)
	{
		State.TargetPercent = Percent;
		State.TrailingPercent = Percent;
		State.DelayRemaining = 0.0f;
		State.bInitialized = true;
		if (DamageBar) { DamageBar->SetPercent(Percent); }
		return;
	}
	if (FMath::IsNearlyEqual(Percent, State.TargetPercent))
	{
		return;
	}

	State.TargetPercent = Percent;
	// 每次新傷害都重新等待，避免紅色層在連段中提早追上最新的即時血量。
	State.DelayRemaining = HealthDamageDelaySeconds;
}

void UFightingBattleHUD::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// Slate 焦點變更不依賴遊戲時間；只同步提示，不輪詢戰鬥資料或再播音效。
	UButton* First;
	UButton* Second;
	GetActiveMenuButtons(First, Second);
	for (UButton* Button : { First, Second })
	{
		if (Button && Button->HasKeyboardFocus() && SelectedButton != Button)
		{
			SelectedButton = Button;
			UpdateMenuFocusVisuals();
		}
	}
	const UWorld* World = GetWorld();
	const float WorldDeltaSeconds = World && !World->IsPaused() ? World->GetDeltaSeconds() : 0.0f;
	AdvanceDamageBar(PlayerDamageBar, PlayerHealthState, WorldDeltaSeconds);
	AdvanceDamageBar(CpuDamageBar, CpuHealthState, WorldDeltaSeconds);
	AdvanceHealthShake(PlayerHealthBar, PlayerDamageBar, PlayerHealthState, WorldDeltaSeconds);
	AdvanceHealthShake(CpuHealthBar, CpuDamageBar, CpuHealthState, WorldDeltaSeconds);
	// 命中分類頭頂標籤：擁有者 Pawn 是 1P，它的對手是 CPU（雙人模式為 2P）。
	const AFightingCharacter* PlayerFighter = Cast<AFightingCharacter>(GetOwningPlayerPawn());
	UpdateHitClassLabel(PlayerHitClassText, PlayerFighter);
	UpdateHitClassLabel(CpuHitClassText, PlayerFighter ? PlayerFighter->GetOpponent() : nullptr);
}

void UFightingBattleHUD::UpdateHitClassLabel(UTextBlock* Label, const AFightingCharacter* Fighter) const
{
	if (!Label) { return; }
	const UWorld* World = GetWorld();
	APlayerController* Controller = GetOwningPlayer();
	// 與 Debug 面板相同的資料與 1 秒顯示時間；分類在命中當下由攻擊方寫入受擊方（Week 11）。
	constexpr double LabelSeconds = 1.0;
	const EFightingHitClassification Classification = IsValid(Fighter) ? Fighter->LastReceivedHitClassification : EFightingHitClassification::None;
	const double Age = IsValid(Fighter) && World ? World->GetTimeSeconds() - Fighter->LastReceivedHitClassificationTime : LabelSeconds + 1.0;
	FVector2D ScreenPosition;
	// 緊貼頭頂上方 15 cm（使用者驗收時覺得原本的 60 cm 太高）；與 Debug 面板標籤（30 cm）位置接近，兩者同時開時可能部分重疊。
	const bool bVisible = Classification != EFightingHitClassification::None && Fighter->LastReceivedHitClassificationTime >= 0.0
		&& Age <= LabelSeconds && Controller
		&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Controller,
			Fighter->GetActorLocation() + FVector(0.0, 0.0, Fighter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 15.0),
			ScreenPosition, false);
	if (!bVisible)
	{
		Label->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	// 文字與顏色與 Debug 面板一致：破招橘、截擊青、確反紅。只有破招有傷害與硬直加成。
	const TCHAR* Text = Classification == EFightingHitClassification::CounterHit ? TEXT("破招 COUNTER HIT")
		: Classification == EFightingHitClassification::Interrupt ? TEXT("截擊 INTERRUPT") : TEXT("確反 PUNISH COUNTER");
	const FLinearColor Color = Classification == EFightingHitClassification::CounterHit ? FLinearColor(1.0f, 0.6f, 0.1f)
		: Classification == EFightingHitClassification::Interrupt ? FLinearColor(0.2f, 0.9f, 1.0f) : FLinearColor(1.0f, 0.2f, 0.2f);
	Label->SetText(FText::FromString(Text));
	Label->SetColorAndOpacity(FSlateColor(Color));
	if (UCanvasPanelSlot* LabelSlot = Cast<UCanvasPanelSlot>(Label->Slot))
	{
		LabelSlot->SetPosition(ScreenPosition);
	}
	Label->SetVisibility(ESlateVisibility::HitTestInvisible);
}

bool UFightingBattleHUD::ShouldShakeHealthBar(bool bDecrease, float Percent, float LowRatio)
{
	return bDecrease && Percent > LowRatio;
}

bool UFightingBattleHUD::IsLowHealth(float Percent, float LowRatio)
{
	return Percent <= LowRatio;
}

float UFightingBattleHUD::EvaluateHealthShakeOffset(float Elapsed, float Duration, float Amplitude, float Frequency)
{
	if (Duration <= 0.0f || Elapsed < 0.0f || Elapsed >= Duration) { return 0.0f; }
	// 線性衰減的正弦：t=0 從原位開始，到時長時振幅衰減為 0，回到原位不跳動。
	return Amplitude * (1.0f - Elapsed / Duration) * FMath::Sin(2.0f * PI * Frequency * Elapsed);
}

void UFightingBattleHUD::ApplyLowHealthStyle(UProgressBar* Bar, FHealthBarAnimationState& State, bool bLow) const
{
	if (!Bar || State.bLowHealth == bLow) { return; }
	if (!State.bSavedStyle)
	{
		// WBP 設定的原始樣式只保存一次，之後每次解除都還原同一份。
		State.SavedStyle = Bar->GetWidgetStyle();
		State.SavedFillColor = Bar->GetFillColorAndOpacity();
		State.bSavedStyle = true;
	}
	State.bLowHealth = bLow;
	if (!bLow)
	{
		Bar->SetWidgetStyle(State.SavedStyle);
		Bar->SetFillColorAndOpacity(State.SavedFillColor);
		return;
	}
	if (LowHealthFillMaterial)
	{
		// 材質自己決定紅色與脈動，填色改白色避免再被原本的青綠色染色。
		FProgressBarStyle CriticalStyle = State.SavedStyle;
		CriticalStyle.FillImage.SetResourceObject(LowHealthFillMaterial);
		Bar->SetWidgetStyle(CriticalStyle);
		Bar->SetFillColorAndOpacity(FLinearColor::White);
	}
	else
	{
		Bar->SetFillColorAndOpacity(FLinearColor(0.9f, 0.05f, 0.05f));
	}
}

void UFightingBattleHUD::AdvanceHealthShake(UProgressBar* HealthBar, UProgressBar* DamageBar, FHealthBarAnimationState& State, float DeltaSeconds) const
{
	if (State.ShakeElapsed < 0.0f) { return; }
	// DeltaSeconds 是 World 時間：暫停時為 0，震動停在當下位置。
	State.ShakeElapsed += DeltaSeconds;
	const float Offset = EvaluateHealthShakeOffset(State.ShakeElapsed, HealthShakeSeconds, HealthShakeAmplitude, HealthShakeFrequency);
	if (State.ShakeElapsed >= HealthShakeSeconds) { State.ShakeElapsed = -1.0f; }
	// 只改畫面位移（RenderTranslation），不影響 Canvas 版面；兩層一起移動，紅色延遲層不會露出錯位。
	const FVector2D Translation(Offset, 0.0f);
	if (HealthBar) { HealthBar->SetRenderTranslation(Translation); }
	if (DamageBar) { DamageBar->SetRenderTranslation(Translation); }
}

void UFightingBattleHUD::AdvanceDamageBar(UProgressBar* Bar, FHealthBarAnimationState& State, float DeltaSeconds)
{
	if (!Bar || !State.bInitialized || DeltaSeconds <= 0.0f || State.TrailingPercent <= State.TargetPercent)
	{
		return;
	}

	float CatchupDelta = DeltaSeconds;
	if (State.DelayRemaining > 0.0f)
	{
		if (CatchupDelta <= State.DelayRemaining)
		{
			State.DelayRemaining -= CatchupDelta;
			return;
		}
		CatchupDelta -= State.DelayRemaining;
		State.DelayRemaining = 0.0f;
	}

	State.TrailingPercent = FMath::Max(State.TargetPercent,
		State.TrailingPercent - HealthDamageCatchupPerSecond * CatchupDelta);
	Bar->SetPercent(State.TrailingPercent);
}

void UFightingBattleHUD::ShowState(const FFightingHUDState& Snapshot)
{
	bResultButtonsVisible = Snapshot.bValid && !Snapshot.bResetPending && Snapshot.MatchState.bFinished;
	// 選單外點仍由 HUD 接住以保留焦點，一般對戰則不佔用 viewport 滑鼠事件。
	SetVisibility(bPauseMenuVisible || bResultButtonsVisible ? ESlateVisibility::Visible : ESlateVisibility::SelfHitTestInvisible);
	if (!bPauseMenuVisible && !bResultButtonsVisible && SelectedButton.IsValid())
	{
		SelectedButton.Reset();
		UpdateMenuFocusVisuals();
	}
	if (TimerText)
	{
		TimerText->SetText(FText::FromString(Snapshot.bValid
			? FString::Printf(TEXT("%02d″%02d"), Snapshot.Centiseconds / 100, Snapshot.Centiseconds % 100) : TEXT("--″--")));
	}
	FString Prompt;
	// 雙人對戰時以 1P／2P 稱呼雙方；勝負資料本身仍是 Player／Cpu 身分，只換顯示文字。
	const AFightingGameMode* HudMode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
	const bool bVersusText = HudMode && HudMode->IsVersusMatch();
	switch (Snapshot.Prompt)
	{
	case EFightingHUDPrompt::Round: Prompt = FString::Printf(TEXT("ROUND #%d"), Snapshot.MatchState.DisplayRound); break;
	case EFightingHUDPrompt::Ready: Prompt = TEXT("READY"); break;
	case EFightingHUDPrompt::Fight: Prompt = TEXT("FIGHT"); break;
	case EFightingHUDPrompt::PlayerWins: Prompt = bVersusText ? TEXT("1P WINS") : TEXT("PLAYER WINS"); break;
	case EFightingHUDPrompt::CpuWins: Prompt = bVersusText ? TEXT("2P WINS") : TEXT("CPU WINS"); break;
	case EFightingHUDPrompt::Draw: Prompt = TEXT("DRAW"); break;
	case EFightingHUDPrompt::YouWin: Prompt = bVersusText ? TEXT("1P WIN") : TEXT("YOU WIN"); break;
	case EFightingHUDPrompt::YouLose: Prompt = bVersusText ? TEXT("2P WIN") : TEXT("YOU LOSE"); break;
	default: break;
	}
	if (PromptText) { PromptText->SetText(FText::FromString(Prompt)); }
	// 挑戰 3：雙方血條下方顯示本回合累計傷害；其他模式收起。
	const ESlateVisibility ScoreVisibility = Snapshot.bShowDamageScore ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (PlayerDamageScoreText)
	{
		PlayerDamageScoreText->SetVisibility(ScoreVisibility);
		PlayerDamageScoreText->SetText(FText::FromString(FString::Printf(TEXT("DAMAGE %d"), Snapshot.PlayerDamageScore)));
	}
	if (CpuDamageScoreText)
	{
		CpuDamageScoreText->SetVisibility(ScoreVisibility);
		CpuDamageScoreText->SetText(FText::FromString(FString::Printf(TEXT("DAMAGE %d"), Snapshot.CpuDamageScore)));
	}
	if (PlayerWinInner) { PlayerWinInner->SetBrushColor(Snapshot.MatchState.PlayerWins >= 1 ? WinColor : EmptyWinColor); }
	if (PlayerWinOuter) { PlayerWinOuter->SetBrushColor(Snapshot.MatchState.PlayerWins >= 2 ? WinColor : EmptyWinColor); }
	if (CpuWinInner) { CpuWinInner->SetBrushColor(Snapshot.MatchState.CpuWins >= 1 ? WinColor : EmptyWinColor); }
	if (CpuWinOuter) { CpuWinOuter->SetBrushColor(Snapshot.MatchState.CpuWins >= 2 ? WinColor : EmptyWinColor); }
	if (RematchButton)
	{
		RematchButton->SetVisibility(Snapshot.bValid && !Snapshot.bResetPending && Snapshot.MatchState.bFinished
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (MenuButton)
	{
		MenuButton->SetVisibility(Snapshot.bValid && !Snapshot.bResetPending && Snapshot.MatchState.bFinished
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}
