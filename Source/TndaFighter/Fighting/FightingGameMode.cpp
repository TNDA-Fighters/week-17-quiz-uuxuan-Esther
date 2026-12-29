// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingGameMode.h"
#include "FightingCameraActor.h"
#include "FightingCpuCharacter.h"
#include "FightingCpuController.h"
#include "FightingHealthComponent.h"
#include "FightingPlayerCharacter.h"
#include "FightingPlayerController.h"
#include "FightingBattleHUD.h"
#include "FightingFeedbackSettings.h"
#include "FightingScenario.h"
#include "GameFlow/TndaGameFlowSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/PlayerStartPIE.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "TndaFighter.h"
#include "TndaFighterActorTags.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Misc/MessageDialog.h"
#endif

AFightingGameMode::AFightingGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
}

bool AFightingGameMode::RequestRoundReset()
{
	return RequestReset(false);
}

bool AFightingGameMode::RequestMatchReset()
{
	return RequestReset(true);
}

bool AFightingGameMode::RequestReset(bool bNewMatch)
{
	if (MatchState.bFinished != bNewMatch || bStartupFailed || !bRoundInitialized || bResetRequested || bResetInProgress || bQueuedTimerReset || !HasValidRoundParticipants()) { return false; }
	if (bPublishingTimer)
	{
		bQueuedTimerReset = true;
		bQueuedMatchReset = bNewMatch;
		return true;
	}
	bResetRequested = true;
	bMatchResetRequested = bNewMatch;
	// 情境先還原教師設定及釋放送招權，再關閉行動；等待 Fight 的情境也不能跨回合存活。
	FightingScenario::CancelForWorld(GetWorld(), TEXT("reset"));
	if (AFightingCpuController* Controller = Cast<AFightingCpuController>(CpuCharacter->GetController())) { Controller->RefreshAIControl(); }
	RoundPlayer->CloseRoundCombat();
	CpuCharacter->CloseRoundCombat();
	PublishRoundTimer();
	return true;
}

void AFightingGameMode::ResetRound()
{
	bResetInProgress = true;
	bAnnouncementSelectionPending = false;
	bReadyAnnouncementSent = false;
	StopAnnouncement();
	IntroStartedAt = -1.0;
	RoundDeadline = -1.0;
	FightDeadline = -1.0;
	FightingScenario::CancelForWorld(GetWorld(), TEXT("reset"));
	++RoundNumber;
	if (bMatchResetRequested)
	{
		bBgmSelectionPending = false;
		FadeOutBgm();
		const int32 NextMatch = MatchState.Match + 1;
		MatchState = FFightingMatchState();
		MatchState.Match = NextMatch;
		LatestRoundResult = FFightingRoundResult();
		bMatchResetRequested = false;
	}
	if (bAdvanceDisplayRound) { ++MatchState.DisplayRound; }
	bAdvanceDisplayRound = false;
	RoundResult = FFightingRoundResult();
	// 挑戰 3 的累計傷害每回合從 0 開始。
	ResetChallengeDamageScores();
	static_cast<AFightingCharacter*>(RoundPlayer)->ResetRoundCombat();
	static_cast<AFightingCharacter*>(CpuCharacter)->ResetRoundCombat();
	// 雙方剛補滿，挑戰 1 才在此把 1P 改為半血；每個新回合（含再來一局）都重新套用。
	ApplyChallengeStartingHealth();
	RoundPlayer->SetActorTransform(PlayerOpeningTransform, false, nullptr, ETeleportType::TeleportPhysics);
	CpuCharacter->SetActorTransform(CpuOpeningTransform, false, nullptr, ETeleportType::TeleportPhysics);
	FVector Direction = CpuCharacter->GetActorLocation() - RoundPlayer->GetActorLocation();
	Direction.Z = 0.0;
	if (!Direction.IsNearlyZero())
	{
		RoundPlayer->SetActorRotation(Direction.Rotation());
		CpuCharacter->SetActorRotation((-Direction).Rotation());
	}
	for (AFightingCharacter* Fighter : { static_cast<AFightingCharacter*>(RoundPlayer), static_cast<AFightingCharacter*>(CpuCharacter) })
	{
		// 出生高度可能高於地面；讓原生重力重新找地板，不能沿用場外的 CurrentFloor。
		Fighter->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	}
	if (!RoundCamera->InitializeForFighters(RoundPlayer, CpuCharacter))
	{
		ReportStartupError(TEXT("重設後格鬥相機初始化失敗，已停止回合流程。"));
		bResetInProgress = bResetRequested = false;
		return;
	}
	if (APlayerController* Controller = Cast<APlayerController>(RoundPlayer->GetController()))
	{
		if (Controller->PlayerCameraManager) { Controller->PlayerCameraManager->SetGameCameraCutThisFrame(); }
	}
	UE_LOG(LogTndaFighter, Log, TEXT("Round reset: round=%d world=%.6f"), RoundNumber, GetWorld()->GetTimeSeconds());
	RoundDeadline = GetWorld()->GetTimeSeconds() + 5.0;
	// 即使原本就在 Preparing，新編號仍只發布一次 Preparing；重入期間保持禁止再次受理。
	RoundState = EFightingRoundState::Preparing;
	bResetRequested = false;
	PublishRoundTimer();
	UE_LOG(LogTndaFighter, Log, TEXT("Round state: round=%d state=Preparing world=%.6f"), RoundNumber, GetWorld()->GetTimeSeconds());
	OnRoundStateChanged.Broadcast(RoundNumber, RoundState);
	bResetInProgress = bResetRequested = false;
	// 清理完成才恢復準備倒數的可用性，同幀通知，避免 HUD 落後 Getter 一幀。
	PublishRoundTimer();
}

FFightingRoundTimer AFightingGameMode::GetRoundTimer() const
{
	FFightingRoundTimer Timer;
	Timer.Round = RoundNumber;
	Timer.State = RoundState;
	Timer.bResetPending = bResetRequested;
	if (bStartupFailed || bResetRequested || bResetInProgress || !bRoundInitialized || !HasValidRoundParticipants()) { return Timer; }
	if (RoundState == EFightingRoundState::RoundOver && RoundResult.bValid)
	{
		Timer.bValid = true;
		Timer.RemainingSeconds = RoundResult.RemainingSeconds;
		return Timer;
	}
	if (IsRoundFight() && FightDeadline >= 0.0)
	{
		Timer.bValid = true;
		Timer.RemainingSeconds = FMath::Max(0.0, FightDeadline - GetWorld()->GetTimeSeconds());
	}
	return Timer;
}

FFightingHUDState AFightingGameMode::GetHUDState() const
{
	FFightingHUDState Snapshot;
	Snapshot.Round = RoundNumber;
	Snapshot.MatchState = MatchState;
	Snapshot.State = RoundState;
	Snapshot.bResetPending = bResetRequested || bResetInProgress;
	if (bStartupFailed || Snapshot.bResetPending || !bRoundInitialized || !HasValidRoundParticipants()) { return Snapshot; }
	const FFightingRoundTimer Timer = GetRoundTimer();
	const double Duration = GetEffectiveRoundDuration();
	const bool bPreparing = RoundState == EFightingRoundState::Preparing || RoundState == EFightingRoundState::Ready;
	Snapshot.bValid = bPreparing ? FMath::IsFinite(Duration) && Duration > 0.0 : Timer.bValid;
	if (!Snapshot.bValid) { return Snapshot; }
	Snapshot.Centiseconds = FFightingHUDState::ToCentiseconds(bPreparing ? Duration : Timer.RemainingSeconds);
	// 挑戰 3：雙方血條下方的累計傷害，與時間同批發布；數字改變時才會重新廣播。
	Snapshot.bShowDamageScore = IsTimedHpBattle();
	Snapshot.PlayerDamageScore = PlayerDamageDealt;
	Snapshot.CpuDamageScore = CpuDamageDealt;
	if (RoundState == EFightingRoundState::RoundOver)
	{
		Snapshot.Prompt = MatchState.bFinished
			? (MatchState.Winner == EFightingRoundWinner::Player ? EFightingHUDPrompt::YouWin : EFightingHUDPrompt::YouLose)
			: RoundResult.bDraw ? EFightingHUDPrompt::Draw
			: RoundResult.Winner == EFightingRoundWinner::Player ? EFightingHUDPrompt::PlayerWins : EFightingHUDPrompt::CpuWins;
		return Snapshot;
	}
	const double Elapsed = IntroStartedAt >= 0.0 ? GetWorld()->GetTimeSeconds() - IntroStartedAt : -1.0;
	if (RoundState == EFightingRoundState::Ready)
	{
		Snapshot.Prompt = Elapsed < 2.0 ? EFightingHUDPrompt::Round : EFightingHUDPrompt::Ready;
	}
	else if (RoundState == EFightingRoundState::Fight && Elapsed >= 4.0 && Elapsed < 4.5)
	{
		Snapshot.Prompt = EFightingHUDPrompt::Fight;
	}
	return Snapshot;
}

void AFightingGameMode::PublishRoundTimer()
{
	if (bPublishingTimer) { return; }
	// 回呼只可能受理一次 Reset；重讀最新快照，不能在廣播後再補發舊回合資料。
	for (;;)
	{
		const FFightingRoundTimer Timer = GetRoundTimer();
		const FFightingHUDState HUDState = GetHUDState();
		const bool bTimerChanged = !(bHasPublishedTimer && Timer.Round == PublishedTimer.Round && Timer.State == PublishedTimer.State
			&& Timer.bValid == PublishedTimer.bValid && Timer.bResetPending == PublishedTimer.bResetPending
			&& (!Timer.bValid || FMath::CeilToDouble(Timer.RemainingSeconds) == FMath::CeilToDouble(PublishedTimer.RemainingSeconds)));
		const bool bHUDChanged = !bHasPublishedHUDState || !(HUDState == PublishedHUDState);
		if (!bTimerChanged && !bHUDChanged) { return; }
		PublishedTimer = Timer;
		bHasPublishedTimer = true;
		PublishedHUDState = HUDState;
		bHasPublishedHUDState = true;
		{
			TGuardValue<bool> Guard(bPublishingTimer, true);
			if (bTimerChanged) { OnRoundTimerChanged.Broadcast(Timer); }
			if (bHUDChanged) { OnHUDStateChanged.Broadcast(HUDState); }
		}
		if (bQueuedTimerReset)
		{
			const bool bNewMatch = bQueuedMatchReset;
			bQueuedTimerReset = false;
			bQueuedMatchReset = false;
			RequestReset(bNewMatch);
		}
	}
}

#if !UE_BUILD_SHIPPING
bool AFightingGameMode::SetScenarioRoundTime(int32 ExpectedRound, double RemainingSeconds, double& PreviousDeadline)
{
	if (!IsRoundFight() || ExpectedRound != RoundNumber || !HasValidRoundParticipants()
		|| !FMath::IsFinite(RemainingSeconds) || RemainingSeconds < 0.0) { return false; }
	const double Deadline = GetWorld()->GetTimeSeconds() + RemainingSeconds;
	if (Deadline > FightDeadline) { return false; }
	PreviousDeadline = FightDeadline;
	FightDeadline = Deadline;
	return true;
}

void AFightingGameMode::RestoreScenarioRoundTime(int32 ExpectedRound, double PreviousDeadline)
{
	if (IsRoundFight() && ExpectedRound == RoundNumber && !RoundResult.bValid
		&& FMath::IsFinite(PreviousDeadline) && PreviousDeadline >= 0.0)
	{
		FightDeadline = PreviousDeadline;
	}
}
#endif

float AFightingGameMode::GetRoundWaitRemainingSeconds() const
{
	return !bStartupFailed && RoundDeadline >= 0.0 && GetWorld()
		? static_cast<float>(FMath::Max(0.0, RoundDeadline - GetWorld()->GetTimeSeconds())) : -1.0f;
}

bool AFightingGameMode::HasValidRoundParticipants() const
{
	const AFightingPlayerController* PlayerController = IsValid(RoundPlayer)
		? Cast<AFightingPlayerController>(RoundPlayer->GetController()) : nullptr;
	const AFightingCpuController* CpuController = IsValid(CpuCharacter)
		? Cast<AFightingCpuController>(CpuCharacter->GetController()) : nullptr;
	return IsValid(RoundPlayer) && IsValid(CpuCharacter) && IsValid(RoundCamera)
		&& RoundPlayer->GetWorld() == GetWorld() && CpuCharacter->GetWorld() == GetWorld()
		&& RoundCamera->GetWorld() == GetWorld()
		&& IsValid(RoundPlayer->GetHealthComponent()) && IsValid(CpuCharacter->GetHealthComponent())
		&& RoundPlayer->GetOpponent() == CpuCharacter && CpuCharacter->GetOpponent() == RoundPlayer
		&& IsValid(PlayerController) && PlayerController->IsLocalPlayerController()
		&& PlayerController->GetPawn() == RoundPlayer && PlayerController->GetViewTarget() == RoundCamera
		&& IsValid(CpuController) && CpuController->GetPawn() == CpuCharacter;
}

FString AFightingGameMode::GetRoundDebugText() const
{
	const float Remaining = GetRoundWaitRemainingSeconds();
	const FFightingRoundTimer Timer = GetRoundTimer();
	return FString::Printf(TEXT("Round %d | RoundState %s | RoundWait %s | RoundTimer %s"), RoundNumber,
		*StaticEnum<EFightingRoundState>()->GetNameStringByValue(static_cast<int64>(RoundState)),
		Remaining >= 0.0f ? *FString::Printf(TEXT("%.3f s"), Remaining) : TEXT("n/a"),
		Timer.bResetPending ? TEXT("reset pending n/a") : Timer.bValid
			? *FString::Printf(TEXT("%.6f s%s"), Timer.RemainingSeconds, Timer.State == EFightingRoundState::RoundOver ? TEXT(" frozen") : TEXT("")) : TEXT("not started n/a"));
}

void AFightingGameMode::SetRoundState(EFightingRoundState State)
{
	if (RoundState == State) { return; }
	RoundState = State;
	if (State == EFightingRoundState::Ready)
	{
		// Ready 階段前兩秒顯示 ROUND；每次正式進入都從頭播，不等 FIGHT 或沿用上一交手。
		PublishBgmCue(EFightingBgmCue::Stage);
		const int32 Index = FMath::Clamp(MatchState.DisplayRound, 1, 5) - 1;
		PublishAnnouncementCue(static_cast<EFightingAnnouncementCue>(Index));
	}
	else if (State == EFightingRoundState::Fight)
	{
		if (GetWorld()->GetTimeSeconds() - IntroStartedAt < 4.5)
		{
			PublishAnnouncementCue(EFightingAnnouncementCue::Fight);
		}
		else
		{
			StopAnnouncement();
		}
	}
	UE_LOG(LogTndaFighter, Log, TEXT("Round state: round=%d state=%s world=%.6f"),
		RoundNumber, *UEnum::GetValueAsString(State), GetWorld()->GetTimeSeconds());
	// 資格先更新，停止 AI 不取消勝方本招、不改教師啟用意圖。
	if (AFightingCpuController* Controller = Cast<AFightingCpuController>(CpuCharacter->GetController()))
	{
		Controller->RefreshAIControl();
	}
	PublishRoundTimer();
	OnRoundStateChanged.Broadcast(RoundNumber, State);
}

void AFightingGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateCrisisBgm();
	if (!bStartupFailed)
	{
		if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>())
		{
			if (Flow->IsStageTravelPending() && Flow->ShouldInjectStageStartupFailure())
			{
				ReportStartupError(TEXT("受控故障：stage1 對局初始化未就緒"));
				return;
			}
			if (Flow->IsMatchRequestActive() && !Flow->IsStageTravelPending() && bRoundInitialized
				&& !bOpeningHeldForTravel && Flow->ShouldInjectStageStartupFailure(true))
			{
				ReportStartupError(TEXT("受控故障：stage1 揭幕後對局初始化未就緒"));
				return;
			}
		}
	}
	if (PendingStartingPlayer.IsValid() && !bStartupFailed)
	{
		UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
		if (!Flow || Flow->GetCombatPreparationState() == ETndaCombatPreparationState::Failed)
		{
			PendingStartingPlayer.Reset();
			ReportStartupError(Flow ? Flow->GetPreparationFailureReason() : TEXT("必要對戰資源準備失敗；角色尚未生成。"));
			return;
		}
		if (Flow->GetCombatPreparationState() == ETndaCombatPreparationState::Ready)
		{
			APlayerController* Player = PendingStartingPlayer.Get();
			PendingStartingPlayer.Reset();
			Super::HandleStartingNewPlayer_Implementation(Player);
		}
	}
	if (bStartupFailed || !bRoundInitialized) { return; }
	if (bOpeningHeldForTravel)
	{
		UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
		if (!Flow || !Flow->IsStageTravelPending()) { return; }
		if (!HasValidRoundParticipants())
		{
			ReportStartupError(TEXT("載入遮罩等待期間，必要對戰角色失效；已停止開場。"));
			return;
		}
		AFightingPlayerController* PlayerController = Cast<AFightingPlayerController>(RoundPlayer->GetController());
		if (IsValid(PlayerController) && IsValid(PlayerController->BattleHUD.Get())
			&& PlayerController->BattleHUD->IsInViewport() && RoundPlayer->IsStandingOnArenaFloor()
			&& CpuCharacter->IsStandingOnArenaFloor() && !RoundPlayer->IsAirborneArcActive()
			&& !CpuCharacter->IsAirborneArcActive())
		{
			if (!Flow->HasStartedViewportHandoff()) { Flow->BeginViewportHandoff(); }
			if (!Flow->HasDrawnPreparedWorld()) { return; }
			Flow->RevealStage();
			if (Flow->IsFailurePresented()) { ReportStartupError(Flow->GetPreparationFailureReason()); return; }
			bOpeningHeldForTravel = false;
			// 從主選單進場時，角色與生命值元件的 BeginPlay（會補滿 HP）晚於開場初始化；
			// 到揭幕這一刻所有角色都已開始遊戲，挑戰 1 的半血才不會被補滿覆蓋，畫面揭開前就是半血。
			ApplyChallengeStartingHealth();
			RoundDeadline = GetWorld()->GetTimeSeconds() + 5.0;
			UE_LOG(LogTndaFighter, Log, TEXT("Stage revealed; opening preparation starts at world=%.6f"), GetWorld()->GetTimeSeconds());
		}
		return;
	}
	if (!HasValidRoundParticipants())
	{
		ReportStartupError(TEXT("回合必要對象失效：請檢查雙向配對、Controller 的 Possess 與共用相機 View Target。流程已停止，不產生回合結果。"));
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (bResetRequested || (RoundState == EFightingRoundState::RoundOver && !MatchState.bFinished && RoundDeadline >= 0.0 && Now >= RoundDeadline))
	{
		if (!bResetRequested)
		{
			if (!RequestRoundReset()) { return; }
			bAdvanceDisplayRound = !RoundResult.bDraw;
		}
		ResetRound();
		return;
	}
	if (RoundState == EFightingRoundState::Preparing)
	{
		if (RoundPlayer->IsStandingOnArenaFloor() && CpuCharacter->IsStandingOnArenaFloor()
			&& !RoundPlayer->IsAirborneArcActive() && !CpuCharacter->IsAirborneArcActive())
		{
			RoundDeadline = Now + 4.0;
			IntroStartedAt = Now;
			SetRoundState(EFightingRoundState::Ready);
		}
		else if (Now >= RoundDeadline)
		{
			ReportStartupError(TEXT("Preparing 超過 5 遊戲秒仍未站穩戰鬥區域，已停止開戰。請檢查出生高度、場地碰撞與 ArenaFloor；完整資訊見 Output Log。"));
		}
	}
	else if (RoundState == EFightingRoundState::Ready && Now >= RoundDeadline)
	{
		// READY 期間若必要落地條件喪失，不能在期限到達時放行空中或場外角色。
		if (!RoundPlayer->IsStandingOnArenaFloor() || !CpuCharacter->IsStandingOnArenaFloor())
		{
			ReportStartupError(TEXT("READY 期滿時角色未站穩戰鬥區域，已停止開戰；請檢查場地與角色位移。"));
			return;
		}
		const double Duration = GetEffectiveRoundDuration();
		if (!FMath::IsFinite(Duration) || Duration <= 0.0)
		{
			ReportStartupError(TEXT("GameMode Class Defaults 的 Round Duration Seconds 必須為有限且大於 0 的遊戲秒數。已停止開戰；請修正設定，完整資訊見 Output Log。"));
			return;
		}
		// 期限沿開場起點計算，大幀跨過 READY 不額外延長戰鬥或 FIGHT 提示。
		FightDeadline = RoundDeadline + Duration;
		RoundDeadline = -1.0;
		SetRoundState(EFightingRoundState::Fight);
	}
	else if (RoundState == EFightingRoundState::Ready && !bReadyAnnouncementSent && Now - IntroStartedAt >= 2.0)
	{
		bReadyAnnouncementSent = true;
		PublishAnnouncementCue(EFightingAnnouncementCue::Ready);
	}
	PublishRoundTimer();
}

void AFightingGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	if (bStartupFailed) { return; }
	UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
	if (!Flow || !IsValid(NewPlayer))
	{
		ReportStartupError(TEXT("缺少本機玩家或跨關卡資源管理者，不能開始對戰。"));
		return;
	}
	if (Flow->GetCombatPreparationState() == ETndaCombatPreparationState::Idle)
	{
		Flow->BeginDirectStagePreparation(GetWorld());
	}
	if (Flow->GetCombatPreparationState() == ETndaCombatPreparationState::Ready)
	{
		Super::HandleStartingNewPlayer_Implementation(NewPlayer);
	}
	else
	{
		// 正式進場通常在 loading 已準備完；直接 PIE 則把標準生成延後到同一準備結果。
		PendingStartingPlayer = NewPlayer;
	}
}

FFightingRoundResult AFightingGameMode::ResolveRoundResult(int32 Round, EFightingKnockOutCause PlayerCause,
	EFightingKnockOutCause CpuCause, int32 PlayerHealth, int32 CpuHealth, bool bTimeExpired, double RemainingSeconds)
{
	FFightingRoundResult Result;
	const bool bPlayerLost = PlayerCause != EFightingKnockOutCause::None;
	const bool bCpuLost = CpuCause != EFightingKnockOutCause::None;
	if (!bPlayerLost && !bCpuLost && !bTimeExpired) { return Result; }
	Result.bValid = true;
	Result.Round = Round;
	Result.PlayerCause = PlayerCause;
	Result.CpuCause = CpuCause;
	Result.PlayerHealth = PlayerHealth;
	Result.CpuHealth = CpuHealth;
	Result.RemainingSeconds = FMath::Max(0.0, RemainingSeconds);
	if (!bPlayerLost && !bCpuLost)
	{
		Result.Reason = EFightingRoundReason::TimeOver;
		Result.bDraw = PlayerHealth == CpuHealth;
		if (!Result.bDraw)
		{
			Result.Winner = PlayerHealth > CpuHealth ? EFightingRoundWinner::Player : EFightingRoundWinner::Cpu;
			if (Result.Winner == EFightingRoundWinner::Player) { Result.CpuCause = EFightingKnockOutCause::TimeOver; }
			else { Result.PlayerCause = EFightingKnockOutCause::TimeOver; }
		}
		return Result;
	}
	Result.bDraw = bPlayerLost && bCpuLost;
	if (Result.bDraw)
	{
		Result.Reason = PlayerCause != CpuCause ? EFightingRoundReason::MixedKnockout
			: PlayerCause == EFightingKnockOutCause::Depleted ? EFightingRoundReason::DoubleKO : EFightingRoundReason::DoubleRingOut;
	}
	else
	{
		Result.Winner = bPlayerLost ? EFightingRoundWinner::Cpu : EFightingRoundWinner::Player;
		Result.Reason = (bPlayerLost ? PlayerCause : CpuCause) == EFightingKnockOutCause::Depleted
			? EFightingRoundReason::KO : EFightingRoundReason::RingOut;
	}
	return Result;
}

FFightingRoundResult AFightingGameMode::ApplyChallengeToRoundResult(const FFightingRoundResult& Result, ETndaChallengeMode Challenge,
	int32 PlayerDamage, int32 CpuDamage)
{
	FFightingRoundResult Adjusted = Result;
	if (!Result.bValid || Challenge != ETndaChallengeMode::TimedHpBattle) { return Adjusted; }
	// 限時血量戰的時間到：不比剩餘 HP，改比本回合累計打中對方的傷害；多者勝、敗方成因 TimeOver，相同平手。
	if (Result.Reason == EFightingRoundReason::TimeOver)
	{
		Adjusted.PlayerCause = EFightingKnockOutCause::None;
		Adjusted.CpuCause = EFightingKnockOutCause::None;
		Adjusted.bDraw = PlayerDamage == CpuDamage;
		Adjusted.Winner = Adjusted.bDraw ? EFightingRoundWinner::None
			: PlayerDamage > CpuDamage ? EFightingRoundWinner::Player : EFightingRoundWinner::Cpu;
		if (Adjusted.Winner == EFightingRoundWinner::Player) { Adjusted.CpuCause = EFightingKnockOutCause::TimeOver; }
		else if (Adjusted.Winner == EFightingRoundWinner::Cpu) { Adjusted.PlayerCause = EFightingKnockOutCause::TimeOver; }
		return Adjusted;
	}
	// 限時血量戰只能靠時間到分勝負；出界（單方或雙方）一律平手、不計分，回合重打。
	if (Result.Reason == EFightingRoundReason::RingOut || Result.Reason == EFightingRoundReason::DoubleRingOut)
	{
		Adjusted.Winner = EFightingRoundWinner::None;
		Adjusted.bDraw = true;
	}
	return Adjusted;
}

bool AFightingGameMode::SubmitResolvedRound(int32 ExpectedRound, AFightingCharacter* PairMember)
{
	if (!IsRoundFight() || ExpectedRound != RoundNumber || RoundResult.bValid || !HasValidRoundParticipants()
		|| (PairMember != RoundPlayer && PairMember != CpuCharacter)) { return false; }
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bTimeExpired = FightDeadline >= 0.0 && Now >= FightDeadline;
	// 先照一般規則算出結果，再交給挑戰規則調整；兩段都是純函式，方便自動測試。
	const FFightingRoundResult Result = ApplyChallengeToRoundResult(ResolveRoundResult(RoundNumber,
		RoundPlayer->GetKnockOutCause(), CpuCharacter->GetKnockOutCause(),
		RoundPlayer->GetHealthComponent()->CurrentHealth, CpuCharacter->GetHealthComponent()->CurrentHealth,
		bTimeExpired, GetRoundTimer().RemainingSeconds), GetActiveChallenge(), PlayerDamageDealt, CpuDamageDealt);
	if (!Result.bValid) { return false; }
	RoundResult = Result;
	LatestRoundResult = Result;
	// RoundResult 的唯一提交護欄先成立，事件重入不能再次替同一交手加分。
	if (Result.Winner == EFightingRoundWinner::Player) { ++MatchState.PlayerWins; }
	else if (Result.Winner == EFightingRoundWinner::Cpu) { ++MatchState.CpuWins; }
	MatchState.bFinished = MatchState.PlayerWins == 2 || MatchState.CpuWins == 2;
	if (MatchState.bFinished)
	{
		MatchState.Winner = Result.Winner;
		MatchState.FinalRound = Result;
	}
	const FFightingMatchState FinishedMatch = MatchState;
	RoundDeadline = MatchState.bFinished ? -1.0 : Now + 2.5;
	RoundPlayer->CloseRoundCombat();
	CpuCharacter->CloseRoundCombat();
	// 先保存不可變結果再套用到期敗北；不能把 TimeOver 終態重新當成 KO 輸入仲裁。
	if (Result.PlayerCause == EFightingKnockOutCause::TimeOver) { RoundPlayer->BeginKnockedOut(EFightingKnockOutCause::TimeOver); }
	if (Result.CpuCause == EFightingKnockOutCause::TimeOver) { CpuCharacter->BeginKnockedOut(EFightingKnockOutCause::TimeOver); }
	RoundPlayer->ResolveMatchOutcome();
	CpuCharacter->ResolveMatchOutcome();
	SetRoundState(EFightingRoundState::RoundOver);
	PublishAnnouncementCue(Result.bDraw ? EFightingAnnouncementCue::Draw
		: Result.Reason == EFightingRoundReason::RingOut ? EFightingAnnouncementCue::RingOut
		: Result.Reason == EFightingRoundReason::TimeOver ? EFightingAnnouncementCue::TimeUp
		: EFightingAnnouncementCue::KO);
	UE_LOG(LogTndaFighter, Log,
		TEXT("Round result: round=%d winner=%s draw=%d reason=%s player_hp=%d cpu_hp=%d player_damage=%d cpu_damage=%d player_cause=%s cpu_cause=%s frame=%llu world=%.6f remaining=%.6f expired=%d"),
		Result.Round, Result.bDraw ? TEXT("None") : Result.Winner == EFightingRoundWinner::Player ? TEXT("1P") : IsVersusMatch() ? TEXT("2P") : TEXT("CPU"),
		Result.bDraw, *UEnum::GetValueAsString(Result.Reason), Result.PlayerHealth, Result.CpuHealth, PlayerDamageDealt, CpuDamageDealt,
		*UEnum::GetValueAsString(Result.PlayerCause), *UEnum::GetValueAsString(Result.CpuCause), GFrameCounter, Now, Result.RemainingSeconds, bTimeExpired);
	OnRoundResult.Broadcast(Result);
	if (FinishedMatch.bFinished)
	{
		PublishBgmCue(FinishedMatch.Winner == EFightingRoundWinner::Player
			? EFightingBgmCue::Win : EFightingBgmCue::Lose);
		OnMatchFinished.Broadcast(FinishedMatch);
	}
	return true;
}

bool AFightingGameMode::ShouldPlayCrisisBgm(int32 CurrentHealth, int32 MaxHealth, float Ratio)
{
	return MaxHealth > 0 && static_cast<float>(CurrentHealth) <= static_cast<float>(MaxHealth) * FMath::Clamp(Ratio, 0.0f, 1.0f);
}

void AFightingGameMode::UpdateCrisisBgm()
{
	// 只在回合進行中、整場未結束時判斷；RoundOver 期間維持目前音樂，避免結算時來回切換。下一回合 Ready 會發 Stage 自然切回。
	if (!bEnableBgm || !IsRoundFight() || MatchState.bFinished || !HasValidRoundParticipants()) { return; }
	const UFightingHealthComponent* PlayerHealth = RoundPlayer->GetHealthComponent();
	if (!IsValid(PlayerHealth)) { return; }
	const bool bCrisis = ShouldPlayCrisisBgm(PlayerHealth->CurrentHealth, PlayerHealth->MaxHealth, CrisisHealthRatio);
	if (bCrisis == bCrisisBgmActive) { return; }
	UE_LOG(LogTndaFighter, Log, TEXT("Crisis BGM: %s player_hp=%d/%d ratio=%.2f"),
		bCrisis ? TEXT("on") : TEXT("off"), PlayerHealth->CurrentHealth, PlayerHealth->MaxHealth, CrisisHealthRatio);
	// PublishBgmCue 會依 Cue 設定旗標；這裡只決定要切去哪一首。
	PublishBgmCue(bCrisis ? EFightingBgmCue::Crisis : EFightingBgmCue::Stage);
}

void AFightingGameMode::PublishBgmCue(EFightingBgmCue Cue)
{
	// Stage／Win／Lose 都代表離開危機音樂；只有 Crisis 會設定旗標（crisis-bgm）。
	bCrisisBgmActive = Cue == EFightingBgmCue::Crisis;
	if (!bEnableBgm) { return; }
	bBgmSelectionPending = true;
	PendingBgmMatch = MatchState.Match;
	PendingBgmCue = Cue;
	ReceiveBgmCue(Cue, PendingBgmMatch);
	bBgmSelectionPending = false;
}

void AFightingGameMode::PlayBgmCue(EFightingBgmCue Cue, int32 MatchSerial, const FFightingBgmSelection& Selection)
{
	if (!bBgmSelectionPending || !bEnableBgm || MatchSerial != MatchState.Match
		|| MatchSerial != PendingBgmMatch || Cue != PendingBgmCue) { return; }
	bBgmSelectionPending = false;
	TransitionBgm(Selection, Cue == EFightingBgmCue::Stage ? TEXT("StageBgm")
		: Cue == EFightingBgmCue::Win ? TEXT("WinBgm")
		: Cue == EFightingBgmCue::Crisis ? TEXT("CrisisBgm") : TEXT("LoseBgm"));
}

void AFightingGameMode::SetBgmEnabled(bool bEnabled)
{
	if (bEnableBgm == bEnabled) { return; }
	bEnableBgm = bEnabled;
	if (!bEnabled)
	{
		bBgmSelectionPending = false;
		FadeOutBgm();
	}
}

UFightingFeedbackSettings* AFightingGameMode::GetBgmSettings() const
{
	return IsValid(RoundPlayer) ? RoundPlayer->FeedbackSettings : nullptr;
}

UFightingFeedbackSettings* AFightingGameMode::GetAnnouncementSettings() const
{
	return GetFeedbackSettings();
}

UFightingFeedbackSettings* AFightingGameMode::GetFeedbackSettings() const
{
	return IsValid(RoundPlayer) ? RoundPlayer->FeedbackSettings : nullptr;
}

void AFightingGameMode::PublishAnnouncementCue(EFightingAnnouncementCue Cue)
{
	StopAnnouncement();
	if (!bEnableAnnouncements) { return; }
	bAnnouncementSelectionPending = true;
	PendingAnnouncementRound = RoundNumber;
	PendingAnnouncementCue = Cue;
	ReceiveAnnouncementCue(Cue, RoundNumber);
	bAnnouncementSelectionPending = false;
}

void AFightingGameMode::PlayAnnouncementCue(EFightingAnnouncementCue Cue, int32 RoundSerial, const FFightingAnnouncementSelection& Selection)
{
	if (!bAnnouncementSelectionPending || !bEnableAnnouncements || bResetRequested || bResetInProgress || RoundSerial != RoundNumber
		|| RoundSerial != PendingAnnouncementRound || Cue != PendingAnnouncementCue) { return; }
	bAnnouncementSelectionPending = false;
	if (!IsValid(Selection.Sound))
	{
		if (!MissingAnnouncementWarnings.Contains(Cue))
		{
			MissingAnnouncementWarnings.Add(Cue);
			UE_LOG(LogTndaFighter, Warning, TEXT("Announcement missing asset: round=%d cue=%s settings=%s"),
				RoundSerial, *UEnum::GetValueAsString(Cue), *GetPathNameSafe(GetAnnouncementSettings()));
		}
		return;
	}
	UAudioComponent* Next = UGameplayStatics::CreateSound2D(this, Selection.Sound,
		FMath::Max(0.0f, Selection.Volume), FMath::Max(0.01f, Selection.Pitch), 0.0f, nullptr, false, true);
	if (!IsValid(Next)) { return; }
	Next->SetUISound(false);
	CurrentAnnouncement = Next;
	Next->Play();
	UE_LOG(LogTndaFighter, Log, TEXT("Announcement played: round=%d cue=%s sound=%s"),
		RoundSerial, *UEnum::GetValueAsString(Cue), *GetNameSafe(Selection.Sound));
}

void AFightingGameMode::SetAnnouncementsEnabled(bool bEnabled)
{
	if (bEnableAnnouncements == bEnabled) { return; }
	bEnableAnnouncements = bEnabled;
	if (!bEnabled)
	{
		bAnnouncementSelectionPending = false;
		StopAnnouncement();
	}
}

void AFightingGameMode::StopAnnouncement()
{
	if (CurrentAnnouncement.IsValid()) { CurrentAnnouncement->Stop(); }
	CurrentAnnouncement.Reset();
}

void AFightingGameMode::TransitionBgm(const FFightingBgmSelection& Selection, FName AssetName)
{
	if (!IsValid(Selection.Sound))
	{
		if (!MissingBgmWarnings.Contains(AssetName))
		{
			MissingBgmWarnings.Add(AssetName);
			UE_LOG(LogTndaFighter, Warning, TEXT("BGM missing asset: match=%d asset=%s settings=%s"),
				MatchState.Match, *AssetName.ToString(), *GetPathNameSafe(GetBgmSettings()));
		}
		return;
	}
	if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>())
	{
		// 同曲去重會保留播放位置；ROUND 的場地曲必須明確要求重新起播。
		Flow->TransitionMusic(Selection.Sound, Selection.Volume, Selection.FadeSeconds, AssetName, AssetName == TEXT("StageBgm"));
		UE_LOG(LogTndaFighter, Log, TEXT("BGM transition: match=%d role=%s sound=%s fade_real_seconds=%.3f"),
			MatchState.Match, *AssetName.ToString(), *GetNameSafe(Selection.Sound), Selection.FadeSeconds);
	}
}

void AFightingGameMode::FadeOutBgm()
{
	if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>())
	{
		const UFightingFeedbackSettings* Settings = GetBgmSettings();
		const float FadeSeconds = IsValid(Settings) ? FMath::Max(0.01f, Settings->BgmFadeSeconds) : 1.0f;
		Flow->FadeOutMusic(FadeSeconds);
		UE_LOG(LogTndaFighter, Log, TEXT("BGM fade out: match=%d fade_real_seconds=%.3f"), MatchState.Match, FadeSeconds);
	}
}

int32 AFightingGameMode::ResolveChallengeDamage(const AFightingCharacter* Target, int32 Damage) const
{
	// 只擋 CPU：1P 被打照常扣血；CpuCharacter 是本局唯一的 CPU，避免誤判其他角色。
	if (!IsIronWall() || Damage <= 0 || !IsValid(Target) || Target != CpuCharacter.Get()) { return Damage; }
	UE_LOG(LogTndaFighter, Log, TEXT("Iron wall: blocked damage=%d target=%s"), Damage, *GetNameSafe(Target));
	return 0;
}

void AFightingGameMode::RemoveArenaBoundaryForChallenge()
{
	if (!IsIronWall() || !GetWorld()) { return; }
	// 挑戰 2：場地邊界牆（Tag ArenaBoundary，stage1 的 Wall_00～23）在地面上擋住所有推擠，CPU 不可能被逼出場。
	// 只在這個 World 執行期關閉碰撞並隱藏，不改關卡資產；牆外是 Z=200 的外層高台（不帶 ArenaFloor），
	// 角色被推過擂台邊緣站上去即由既有出界規則判定。新的 stage1 World（其他模式）牆體照舊。
	int32 Removed = 0;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* Wall = *It;
		if (!IsValid(Wall) || !Wall->ActorHasTag(TndaFighterActorTags::ArenaBoundary)) { continue; }
		Wall->SetActorEnableCollision(false);
		Wall->SetActorHiddenInGame(true);
		++Removed;
	}
	UE_LOG(LogTndaFighter, Log, TEXT("Iron wall: removed %d arena boundary walls"), Removed);
}

double AFightingGameMode::GetEffectiveRoundDuration() const
{
	// 一律以 Class Defaults 為基準（與原本行為相同，Fight 期間改屬性不重算），挑戰 1 只乘上 0.5。
	const AFightingGameMode* Defaults = GetClass()->GetDefaultObject<AFightingGameMode>();
	const double BaseDuration = Defaults->RoundDurationSeconds;
	// 挑戰 3 有自己的固定時限（預設 30 秒），不跟一般時限連動。
	if (GetActiveChallenge() == ETndaChallengeMode::TimedHpBattle) { return Defaults->TimedHpRoundSeconds; }
	return GetActiveChallenge() == ETndaChallengeMode::FastTimerHalfHp ? BaseDuration * 0.5 : BaseDuration;
}

void AFightingGameMode::RecordChallengeDamage(const AFightingCharacter* Attacker, int32 Damage)
{
	if (!IsTimedHpBattle() || !IsRoundFight() || Damage <= 0 || !IsValid(Attacker)) { return; }
	const bool bPlayer = Attacker == RoundPlayer.Get();
	const bool bCpu = Attacker == CpuCharacter.Get();
	if (!bPlayer && !bCpu) { return; }
	int32& Total = bPlayer ? PlayerDamageDealt : CpuDamageDealt;
	Total += Damage;
	UE_LOG(LogTndaFighter, Log, TEXT("Damage score: attacker=%s damage=%d total=%d opponent_total=%d"),
		bPlayer ? TEXT("1P") : IsVersusMatch() ? TEXT("2P") : TEXT("CPU"), Damage, Total, bPlayer ? CpuDamageDealt : PlayerDamageDealt);
}

void AFightingGameMode::ResetChallengeDamageScores()
{
	PlayerDamageDealt = 0;
	CpuDamageDealt = 0;
}

void AFightingGameMode::ApplyChallengeStartingHealth()
{
	if (GetActiveChallenge() != ETndaChallengeMode::FastTimerHalfHp || !HasValidRoundParticipants()) { return; }
	UFightingHealthComponent* PlayerHealth = RoundPlayer->GetHealthComponent();
	const UFightingHealthComponent* CpuHealth = CpuCharacter->GetHealthComponent();
	if (!IsValid(PlayerHealth) || !IsValid(CpuHealth)) { return; }
	// 以 CPU 上限為基準取一半（至少 1）；1P 上限不變，血條一開場就只有一半。
	PlayerHealth->SetStartingHealth(FMath::Max(1, CpuHealth->MaxHealth / 2));
	UE_LOG(LogTndaFighter, Log, TEXT("Challenge applied: mode=FastTimerHalfHp duration=%.0f playerHp=%d/%d cpuMax=%d"),
		GetEffectiveRoundDuration(), PlayerHealth->CurrentHealth, PlayerHealth->MaxHealth, CpuHealth->MaxHealth);
	// 這是開場設定不是受傷：血條直接顯示半血，不播放受擊的紅色殘影動畫。
	if (AFightingPlayerController* Controller = Cast<AFightingPlayerController>(RoundPlayer->GetController()))
	{
		Controller->SyncBattleHUDHealth();
	}
}

void AFightingGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	// 只有主選單正式請求才帶模式；直接開 stage1 沒有請求身分，維持預設的單人一般對戰。
	const UTndaGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>() : nullptr;
	const bool bFromMenu = Flow && Flow->IsMatchRequestActive();
	ActiveMatch = bFromMenu ? Flow->GetRequestedMatch() : FTndaMatchRequest();
	UE_LOG(LogTndaFighter, Log, TEXT("Match mode applied: versus=%d challenge=%s source=%s"),
		ActiveMatch.bVersus ? 1 : 0, LexToString(ActiveMatch.Challenge), bFromMenu ? TEXT("menu") : TEXT("direct"));
}

void AFightingGameMode::BeginPlay()
{
	Super::BeginPlay();
	RemoveArenaBoundaryForChallenge();
	UWorld* World = GetWorld();
	if (GEngine && World)
	{
		if (UGameViewportClient* GameViewport = World->GetGameViewport())
		{
			// SetEngineStat 只在尚未啟用時切換，避免 PIE 重啟或玩家先手動開啟後被 toggle 指令反向關閉。
			GEngine->SetEngineStat(World, GameViewport, TEXT("FPS"), true);
		}
	}
}

void AFightingGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bBgmSelectionPending = false;
	bAnnouncementSelectionPending = false;
	StopAnnouncement();
	Super::EndPlay(EndPlayReason);
}

APlayerStart* AFightingGameMode::FindSpawnPoint(FName StartTag)
{
	TArray<AActor*> PlayerStarts;
	UGameplayStatics::GetAllActorsOfClass(this, APlayerStart::StaticClass(), PlayerStarts);
	APlayerStart* Result = nullptr;
	int32 MatchCount = 0;
	for (AActor* Candidate : PlayerStarts)
	{
		APlayerStart* Start = Cast<APlayerStart>(Candidate);
		// PIE 的臨時出生點不屬於關卡配置；即使同名也不能掩蓋缺少出生點的錯誤。
		if (IsValid(Start) && !Start->IsA<APlayerStartPIE>() && Start->PlayerStartTag == StartTag)
		{
			Result = Start;
			++MatchCount;
		}
	}

	if (MatchCount != 1)
	{
		ReportStartupError(FString::Printf(
			TEXT("PlayerStartTag '%s' 必須恰有一個出生點，目前找到 %d 個。\n請放置 Player Start Actor，並設定 Player Start > Player Start Tag；Actor 顯示名稱不作為識別。"),
			*StartTag.ToString(), MatchCount));
		return nullptr;
	}
	return Result;
}

AActor* AFightingGameMode::FindPlayerStart_Implementation(AController* Player, const FString& IncomingName)
{
	if (bStartupFailed)
	{
		return nullptr;
	}

	APlayerStart* PlayerStart = FindSpawnPoint(TEXT("PlayerStart"));
	// 父類會先接受具名入口或 StartSpot 快取；在此統一驗證，避免那些路徑繞過固定出生規則。
	return PlayerStart && FindSpawnPoint(TEXT("CpuStart")) ? PlayerStart : nullptr;
}

bool AFightingGameMode::UpdatePlayerStartSpot(AController* Player, const FString& Portal, FString& OutErrorMessage)
{
	const bool bFound = Super::UpdatePlayerStartSpot(Player, Portal, OutErrorMessage);
	const UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
	if (!bFound && bStartupFailed && Flow && Flow->IsFailurePresented())
	{
		// Login 失敗會銷毀 Controller 並中止 PIE；已接管首錯時保留它承載模態，角色生成仍由失敗旗標封住。
		OutErrorMessage.Reset();
		return true;
	}
	return bFound;
}

APawn* AFightingGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform)
{
	return bStartupFailed ? nullptr : Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform);
}

void AFightingGameMode::FinishRestartPlayer(AController* NewPlayer, const FRotator& StartRotation)
{
	Super::FinishRestartPlayer(NewPlayer, StartRotation);
	if (bStartupFailed || IsValid(CpuCharacter))
	{
		return;
	}

	AFightingPlayerCharacter* PlayerCharacter = NewPlayer ? Cast<AFightingPlayerCharacter>(NewPlayer->GetPawn()) : nullptr;
	if (!IsValid(PlayerCharacter))
	{
		ReportStartupError(TEXT("玩家初始化失敗：Default Pawn Class 必須為 FightingPlayerCharacter 子類，且已成功 Possess。"));
		return;
	}
	APlayerStart* CpuStart = FindSpawnPoint(TEXT("CpuStart"));
	if (!CpuStart)
	{
		return;
	}
	// 出界以腳下地面是否帶 ArenaFloor 判定；漏貼會讓每次著地都被判出界，多貼會讓場外被當成擂台，都必須在開場擋下。
	TArray<AActor*> ArenaFloors;
	UGameplayStatics::GetAllActorsWithTag(this, TndaFighterActorTags::ArenaFloor, ArenaFloors);
	if (ArenaFloors.Num() != 1)
	{
		ReportStartupError(FString::Printf(
			TEXT("Actor Tag '%s' 必須恰有一個 Actor（戰鬥區域地面），目前找到 %d 個。\n請在戰鬥區域地面 Actor 的 Details > Actor > Tags 加上此 Tag；牆頂、外層高台與低樓層不可加上。詳細內容見 Output Log。"),
			*TndaFighterActorTags::ArenaFloor.ToString(), ArenaFloors.Num()));
		return;
	}
	if (!IsValid(CpuClass) || CpuClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		ReportStartupError(TEXT("Class Defaults > Fighting Match > Cpu Class 必須指定有效且非抽象的 FightingCpuCharacter 子類。"));
		return;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Owner = this;
	// 延續原 CPU 出生的碰撞策略；構圖與朝向均使用調整後的位置。
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	CpuCharacter = GetWorld()->SpawnActor<AFightingCpuCharacter>(CpuClass, CpuStart->GetActorTransform(), SpawnParameters);
	if (!IsValid(CpuCharacter))
	{
		ReportStartupError(TEXT("CPU 生成失敗，請檢查 Cpu Class 與 CpuStart 設定。"));
		return;
	}
	if (!PlayerCharacter->SetOpponent(CpuCharacter) || !CpuCharacter->SetOpponent(PlayerCharacter))
	{
		// 配對只允許在開場建立一次；失敗時移除本次 CPU，避免留下只有單向參照的半成品對局。
		CpuCharacter->Destroy();
		CpuCharacter = nullptr;
		ReportStartupError(TEXT("玩家與 CPU 配對失敗；角色不可無效、自我配對或覆寫既有對手。"));
		return;
	}

	FVector DirectionToCpu = CpuCharacter->GetActorLocation() - PlayerCharacter->GetActorLocation();
	DirectionToCpu.Z = 0.0f;
	// 出生點水平重合時保留原朝向，避免由零向量決定任意旋轉；不等待落地或額外 Tick。
	if (!DirectionToCpu.IsNearlyZero())
	{
		PlayerCharacter->SetActorRotation(DirectionToCpu.Rotation());
		CpuCharacter->SetActorRotation((-DirectionToCpu).Rotation());
	}
	UE_LOG(LogTndaFighter, Log, TEXT("Fighters paired and positioned: %s and %s."), *PlayerCharacter->GetName(), *CpuCharacter->GetName());

	AFightingPlayerController* PlayerController = Cast<AFightingPlayerController>(NewPlayer);
	if (!PlayerController || !PlayerController->IsLocalPlayerController())
	{
		ReportStartupError(TEXT("Player Controller Class 必須為本機 FightingPlayerController 子類。"));
		return;
	}
	UClass* CameraClass = FightingCameraClass ? FightingCameraClass.Get() : AFightingCameraActor::StaticClass();
	if (CameraClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		ReportStartupError(TEXT("Class Defaults > Fighting Match > Fighting Camera Class 必須為可生成的 FightingCameraActor 子類，或留空使用原生相機。"));
		return;
	}
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AFightingCameraActor* Camera = GetWorld()->SpawnActor<AFightingCameraActor>(CameraClass, FTransform::Identity, SpawnParameters);
    if (IsValid(Camera))
    {
		// Player 跟 Cpu 都 Spawn 完成後才初始化相機，因為 FightingCameraActor 需要雙方角色的參考來計算構圖。
        if (!Camera->InitializeForFighters(PlayerCharacter, CpuCharacter))
        {
            ReportStartupError(TEXT("格鬥相機初始化失敗，請檢查 Fighting Camera Class 與雙方角色。"));
            return;
        }

		// 同步完成 SpringArm 插槽與 CameraComponent 的位置後才切換；Controller 已停用自動選鏡。
		PlayerController->SetViewTarget(Camera);
		if (PlayerController->PlayerCameraManager)
		{
            // 立即切換鏡頭，避免上一個鏡頭的殘影。
			PlayerController->PlayerCameraManager->SetGameCameraCutThisFrame();
		}
    }
	else {
        ReportStartupError(TEXT("格鬥相機生成失敗，請檢查 Fighting Camera Class 設定。"));
        return;
	}
	// Spawn 的 Possess 早於配對／定位；全部開場步驟成功後才允許正式 AI 執行。
	CpuCharacter->NotifyMatchReady();
	RoundPlayer = PlayerCharacter;
	RoundCamera = Camera;
	PlayerOpeningTransform = PlayerCharacter->GetActorTransform();
	CpuOpeningTransform = CpuCharacter->GetActorTransform();
	bRoundInitialized = true;
	ResetChallengeDamageScores();
	// 第一回合：若角色已 BeginPlay（直接開 stage1 的情形）在此套用；主選單進場則由揭幕時再套用一次。
	ApplyChallengeStartingHealth();
	if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>())
	{
		bOpeningHeldForTravel = Flow->IsStageTravelPending();
	}
	RoundDeadline = bOpeningHeldForTravel ? -1.0 : GetWorld()->GetTimeSeconds() + 5.0;
	// Possess 早於 CPU 配對；此時才接上固定身分的正式 HUD 資料。
	PlayerController->RefreshBattleHUD();
	PublishRoundTimer();
	UE_LOG(LogTndaFighter, Log, TEXT("Round state: round=1 state=Preparing world=%.6f"), GetWorld()->GetTimeSeconds());
}

void AFightingGameMode::ReportStartupError(const FString& Message)
{
	if (bStartupFailed)
	{
		return;
	}
	bStartupFailed = true;
	RoundDeadline = -1.0;
	PublishRoundTimer();
	FString BlueprintName = GetClass()->GetName();
	BlueprintName.RemoveFromEnd(TEXT("_C"));
	const FString ErrorMessage = FString::Printf(TEXT("關卡：%s\nGameMode：%s\n%s"),
		*GetWorld()->GetMapName(), *BlueprintName, *Message);
	UE_LOG(LogTndaFighter, Error, TEXT("%s"), *ErrorMessage);
#if WITH_EDITOR
	const bool bWasPIE = GEditor && GetWorld()->WorldType == EWorldType::PIE;
#endif
	// 正式與直接 stage1 共用單次錯誤提示；確認後正常退出，PIE 不關閉 Editor。
#if WITH_EDITOR
	bool bFailurePresented = false;
#endif
	if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>())
	{
		Flow->ShowPreparationFailure(GetWorld(), ErrorMessage);
#if WITH_EDITOR
		bFailurePresented = Flow->IsFailurePresented();
#endif
	}
#if WITH_EDITOR
	if (bWasPIE && !bFailurePresented)
	{
		FMessageDialog::Open(EAppMsgCategory::Error, EAppMsgType::Ok, EAppReturnType::Ok,
			FText::FromString(ErrorMessage), NSLOCTEXT("FightingGameMode", "StartupErrorTitle", "對局初始化設定錯誤"));
		GEditor->RequestEndPlayMap();
	}
#endif
}
