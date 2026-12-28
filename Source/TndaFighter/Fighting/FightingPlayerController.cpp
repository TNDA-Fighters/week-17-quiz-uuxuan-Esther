// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "FightingCameraActor.h"
#include "FightingPlayerCharacter.h"
#include "FightingGameMode.h"
#include "FightingFeedbackPreviewActor.h"
#include "FightingFeedbackSettings.h"
#include "FightingHealthComponent.h"
#include "FightingBattleHUD.h"
#include "GameFlow/TndaGameFlowSubsystem.h"
#include "Components/Button.h"
#include "Components/AudioComponent.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/IConsoleManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraSystem.h"
#include "GameFramework/WorldSettings.h"
#include "TndaFighter.h"

#if !UE_BUILD_SHIPPING
namespace
{
	/** 除錯熱鍵畫面訊息的固定 key；同 key 的新訊息取代舊訊息，連按時不堆疊。 */
	constexpr uint64 DebugTimeMessageKey = 0x54444254494D45ull;

	/** Num +／- 的時間倍率檔位；每格加倍或減半，兩端即上下限。 */
	constexpr float DebugTimeScales[] = { 0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };

	/** 逐格長度：一個設計幀。 */
	constexpr double DebugStepGameSeconds = 1.0 / 60.0;

#if !UE_BUILD_TEST
	/** 引擎以低 32 位索引；與熱鍵的 0x54494D45 不同，清理僅限這份摘要。 */
	constexpr uint64 RoundTeachingMessageKey = 0x524E4442ull;

	/** Engine 訊息跨 World 共用；只計仍存活的 PIE／Game，不計 Editor 或預覽。 */
	int32 TeachingGameWorldCount()
	{
		int32 Count = 0;
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				const UWorld* World = Context.World();
				if ((Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)
					&& IsValid(World) && !World->bIsTearingDown) { ++Count; }
			}
		}
		return Count;
	}

	/** 角色狀態保留正式英文名，中文只解釋語意，不推導可行動或勝負。 */
	const TCHAR* TeachingCombatState(ECombatState State)
	{
		switch (State)
		{
		case ECombatState::Neutral: return TEXT("待機 Neutral");
		case ECombatState::Attacking: return TEXT("攻擊中 Attacking");
		case ECombatState::Defending: return TEXT("防禦 Defending");
		case ECombatState::Hitstun: return TEXT("受擊硬直 Hitstun");
		case ECombatState::Blockstun: return TEXT("防禦硬直 Blockstun");
		case ECombatState::KnockedOut: return TEXT("擊倒 KnockedOut");
		case ECombatState::Victory: return TEXT("勝利 Victory");
		default: return TEXT("不可用 n/a");
		}
	}

	/** 每次重讀角色與元件，失效時不沿用上一幀 HP／狀態。 */
	FString TeachingFighter(const TCHAR* Side, const AFightingCharacter* Fighter)
	{
		const UFightingHealthComponent* Health = IsValid(Fighter) ? Fighter->GetHealthComponent() : nullptr;
		if (!IsValid(Health)) { return FString::Printf(TEXT("%s HP 不可用｜未就緒 n/a"), Side); }
		return FString::Printf(TEXT("%s HP %d｜%s"), Side, Health->CurrentHealth, TeachingCombatState(Fighter->GetCombatState()));
	}

	/** 原因只翻譯正式列舉，保留成因與血量的獨立性。 */
	const TCHAR* TeachingRoundReason(EFightingRoundReason Reason)
	{
		switch (Reason)
		{
		case EFightingRoundReason::KO: return TEXT("歸零 KO");
		case EFightingRoundReason::RingOut: return TEXT("出界 RingOut");
		case EFightingRoundReason::DoubleKO: return TEXT("雙方歸零 DoubleKO");
		case EFightingRoundReason::DoubleRingOut: return TEXT("雙方出界 DoubleRingOut");
		case EFightingRoundReason::MixedKnockout: return TEXT("混合落敗 MixedKnockout");
		case EFightingRoundReason::TimeOver: return TEXT("時間到 TimeOver");
		default: return TEXT("不可用 n/a");
		}
	}

	/** None 是沒有落敗成因，不代表 HP 為零；出界不自行改寫 HP。 */
	const TCHAR* TeachingKnockOutCause(EFightingKnockOutCause Cause)
	{
		switch (Cause)
		{
		case EFightingKnockOutCause::None: return TEXT("無落敗 None");
		case EFightingKnockOutCause::Depleted: return TEXT("歸零 Depleted");
		case EFightingKnockOutCause::RingOut: return TEXT("出界 RingOut");
		case EFightingKnockOutCause::TimeOver: return TEXT("時間到 TimeOver");
		default: return TEXT("不可用 n/a");
		}
	}

	/** 指令只寫有效本機對局，非法參數不保留待套用設定。 */
	void SetShowRoundDebug(const TArray<FString>& Args, UWorld* World)
	{
		const bool bOn = Args.Num() == 1 && (Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase) || Args[0] == TEXT("1"));
		const bool bOff = Args.Num() == 1 && (Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase) || Args[0] == TEXT("0"));
		if (!bOn && !bOff)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.ShowRoundDebug on|1|off|0"));
			return;
		}
		AFightingPlayerController* Controller = IsValid(World) && World->IsGameWorld()
			? Cast<AFightingPlayerController>(UGameplayStatics::GetPlayerController(World, 0)) : nullptr;
		if (!IsValid(Controller) || !Controller->IsLocalPlayerController() || !World->GetAuthGameMode<AFightingGameMode>())
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("ShowRoundDebug requires an active local Fighting PIE/game World."));
			return;
		}
		Controller->SetRoundDebugEnabled(bOn);
		UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.ShowRoundDebug %s"), bOn ? TEXT("on") : TEXT("off"));
	}

	/** Test／Shipping 不註冊引擎不支援的畫面訊息指令。 */
	FAutoConsoleCommandWithWorldAndArgs ShowRoundDebugCommand(TEXT("tnda.Debug.ShowRoundDebug"),
		TEXT("Show the local round teaching summary: on|1|off|0"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetShowRoundDebug));
#endif
	void RunFeedbackPreview(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1 || Args.Num() > 2)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.PlayFeedback hit|block|trail [1|2|3] | landing | stop"));
			return;
		}
		const FName Kind(*Args[0].ToLower());
		const bool bAttack = Kind == TEXT("hit") || Kind == TEXT("block") || Kind == TEXT("trail");
		if ((!bAttack && Kind != TEXT("landing") && Kind != TEXT("stop")) || (!bAttack && Args.Num() != 1)
			|| (bAttack && Args.Num() == 2 && Args[1] != TEXT("1") && Args[1] != TEXT("2") && Args[1] != TEXT("3")))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("Invalid feedback preview arguments. Usage: tnda.Debug.PlayFeedback hit|block|trail [1|2|3] | landing | stop"));
			return;
		}
		AFightingPlayerController* Controller = IsValid(World) && World->IsGameWorld()
			? Cast<AFightingPlayerController>(UGameplayStatics::GetPlayerController(World, 0)) : nullptr;
		if (!IsValid(Controller) || !Controller->IsLocalPlayerController() || !World->GetAuthGameMode<AFightingGameMode>())
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("PlayFeedback requires an active local Fighting PIE/game World."));
			return;
		}
		if (Kind == TEXT("stop")) { Controller->StopFeedbackPreview(); return; }
		const int32 AttackIndex = bAttack && Args.Num() == 2 ? FCString::Atoi(*Args[1]) - 1 : 0;
		Controller->PlayFeedbackPreview(Kind, AttackIndex);
	}
	FAutoConsoleCommandWithWorldAndArgs PlayFeedbackCommand(TEXT("tnda.Debug.PlayFeedback"),
		TEXT("Preview hit|block|trail [1|2|3], landing, or stop; attack defaults to 1"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunFeedbackPreview));
}
#endif

AFightingPlayerController::AFightingPlayerController()
{
	// GameMode 在雙方定位後指定相機，避免標準玩家初始化再把 View Target 改回 Pawn。
	bAutoManageActiveCameraTarget = false;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	// 摘要在暫停中仍提交；不替 GameMode 推進任何遊戲時間。
	PrimaryActorTick.bTickEvenWhenPaused = true;
#endif
}

void AFightingPlayerController::BeginPlay()
{
	Super::BeginPlay();
	RefreshBattleHUD();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	ObserveRoundTeachingResult();
#endif
}

void AFightingPlayerController::UnbindBattleHUD()
{
	if (BattleHUD) { BattleHUD->OnRematchRequested.RemoveDynamic(this, &AFightingPlayerController::HandleRematchRequested); }
	if (BattleHUD) { BattleHUD->OnMenuRequested.RemoveDynamic(this, &AFightingPlayerController::HandleMenuRequested); }
	if (BattleHUD) { BattleHUD->OnPauseRequested.RemoveDynamic(this, &AFightingPlayerController::ShowPauseMenu); }
	if (BattleHUD) { BattleHUD->OnResumeRequested.RemoveDynamic(this, &AFightingPlayerController::HandleResumeRequested); }
	if (BattleHUD) { BattleHUD->OnSelectionChanged.RemoveDynamic(this, &AFightingPlayerController::HandleHUDSelectionChanged); }
	if (UFightingHealthComponent* Health = PlayerHealthSource.Get()) { Health->OnHealthChanged.RemoveDynamic(this, &AFightingPlayerController::HandleHUDHealthChanged); }
	if (UFightingHealthComponent* Health = CpuHealthSource.Get()) { Health->OnHealthChanged.RemoveDynamic(this, &AFightingPlayerController::HandleHUDHealthChanged); }
	if (AFightingGameMode* Mode = BattleHUDSource.Get())
	{
		Mode->OnRoundStateChanged.RemoveDynamic(this, &AFightingPlayerController::HandleHUDRoundState);
		Mode->OnHUDStateChanged.RemoveDynamic(this, &AFightingPlayerController::HandleHUDStateChanged);
	}
	PlayerHealthSource.Reset();
	CpuHealthSource.Reset();
	BattleHUDSource.Reset();
}

void AFightingPlayerController::RefreshBattleHUD()
{
	UFightingHealthComponent* PreviousPlayerHealth = PlayerHealthSource.Get();
	UFightingHealthComponent* PreviousCpuHealth = CpuHealthSource.Get();
	const bool bWasHUDInViewport = BattleHUD && BattleHUD->IsInViewport();
	UnbindBattleHUD();
	if (!IsLocalPlayerController()) { return; }
	AFightingGameMode* Mode = GetWorld()->GetAuthGameMode<AFightingGameMode>();
	AFightingCharacter* PlayerFighter = Cast<AFightingPlayerCharacter>(GetPawn());
	AFightingCharacter* CpuFighter = PlayerFighter ? PlayerFighter->GetOpponent() : nullptr;
	if (!IsValid(Mode) || !IsValid(PlayerFighter) || !IsValid(CpuFighter))
	{
		CloseSystemMessageBox();
		ClosePauseMenu();
		SetResultUIActive(false);
		if (BattleHUD) { BattleHUD->RemoveFromParent(); BattleHUD = nullptr; }
		return;
	}
	if (!BattleHUD)
	{
		if (!BattleHUDClass) { UE_LOG(LogTndaFighter, Error, TEXT("Battle HUD Class is not configured on %s"), *GetClass()->GetName()); return; }
		BattleHUD = CreateWidget<UFightingBattleHUD>(this, BattleHUDClass);
	}
	if (!BattleHUD) { return; }
	// HUD 本身不吃滑鼠；終局可見的子按鈕才接受操作。
	BattleHUD->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (!BattleHUD->IsInViewport())
	{
		// 重新掛載可能已失去 Slate 焦點；讓正式快照重新建立輸入路由。
		SetResultUIActive(false);
		BattleHUD->AddToViewport();
	}
	BattleHUD->OnRematchRequested.AddUniqueDynamic(this, &AFightingPlayerController::HandleRematchRequested);
	BattleHUD->OnMenuRequested.AddUniqueDynamic(this, &AFightingPlayerController::HandleMenuRequested);
	BattleHUD->OnPauseRequested.AddUniqueDynamic(this, &AFightingPlayerController::ShowPauseMenu);
	BattleHUD->OnResumeRequested.AddUniqueDynamic(this, &AFightingPlayerController::HandleResumeRequested);
	BattleHUD->OnSelectionChanged.AddUniqueDynamic(this, &AFightingPlayerController::HandleHUDSelectionChanged);
	PlayerHealthSource = PlayerFighter->GetHealthComponent();
	CpuHealthSource = CpuFighter->GetHealthComponent();
	BattleHUDSource = Mode;
	// 一般 Round 狀態刷新不能清掉致命一擊的紅層；只有實體／來源生命週期改變才強制同步快照。
	const bool bSynchronizeHealth = !bWasHUDInViewport
		|| PreviousPlayerHealth != PlayerHealthSource.Get() || PreviousCpuHealth != CpuHealthSource.Get();
	BattleHUD->ShowHealth(true, PlayerHealthSource->CurrentHealth, PlayerHealthSource->MaxHealth, bSynchronizeHealth);
	BattleHUD->ShowHealth(false, CpuHealthSource->CurrentHealth, CpuHealthSource->MaxHealth, bSynchronizeHealth);
	HandleHUDStateChanged(Mode->GetHUDState());
	PlayerHealthSource->OnHealthChanged.AddUniqueDynamic(this, &AFightingPlayerController::HandleHUDHealthChanged);
	CpuHealthSource->OnHealthChanged.AddUniqueDynamic(this, &AFightingPlayerController::HandleHUDHealthChanged);
	Mode->OnRoundStateChanged.AddUniqueDynamic(this, &AFightingPlayerController::HandleHUDRoundState);
	Mode->OnHUDStateChanged.AddUniqueDynamic(this, &AFightingPlayerController::HandleHUDStateChanged);
}

void AFightingPlayerController::SyncBattleHUDHealth()
{
	if (!BattleHUD) { return; }
	if (const UFightingHealthComponent* PlayerHealth = PlayerHealthSource.Get())
	{
		BattleHUD->ShowHealth(true, PlayerHealth->CurrentHealth, PlayerHealth->MaxHealth, true);
	}
	if (const UFightingHealthComponent* CpuHealth = CpuHealthSource.Get())
	{
		BattleHUD->ShowHealth(false, CpuHealth->CurrentHealth, CpuHealth->MaxHealth, true);
	}
}

void AFightingPlayerController::HandleHUDHealthChanged(UFightingHealthComponent* Source, int32 Current, int32 Maximum)
{
	if (!BattleHUD) { return; }
	if (Source == PlayerHealthSource.Get()) { BattleHUD->ShowHealth(true, Current, Maximum); }
	else if (Source == CpuHealthSource.Get()) { BattleHUD->ShowHealth(false, Current, Maximum); }
}

void AFightingPlayerController::HandleHUDRoundState(int32 Round, EFightingRoundState State)
{
	RefreshBattleHUD();
}

void AFightingPlayerController::HandleHUDStateChanged(FFightingHUDState Snapshot)
{
#if !UE_BUILD_SHIPPING
	if (Snapshot.bResetPending || (FeedbackPreview.IsValid()
		&& (PreviewMatch != Snapshot.MatchState.Match || PreviewRound != Snapshot.Round)))
	{
		StopFeedbackPreview();
	}
#endif
	if (BattleHUD) { BattleHUD->ShowState(Snapshot); }
	if (HUDMatch != Snapshot.MatchState.Match)
	{
		HUDMatch = Snapshot.MatchState.Match;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
		LatestTeachingResult = BattleHUDSource.IsValid() ? BattleHUDSource->GetLatestRoundResult() : FFightingRoundResult();
#endif
	}
	SetResultUIActive(BattleHUD && Snapshot.bValid && !Snapshot.bResetPending && Snapshot.MatchState.bFinished);
}

void AFightingPlayerController::HandleRematchRequested()
{
	if (ResultLayer.IsActive() && BattleHUDSource.IsValid() && BattleHUDSource->RequestMatchReset())
	{
		PlayUiSound(false);
	}
}

void AFightingPlayerController::HandleMenuRequested()
{
	if (!PauseLayer.IsActive() && !ResultLayer.IsActive()) { return; }
	UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
	if (!Flow) { return; }
	PlayUiSound(false, true);
	ClosePauseMenu();
	SetResultUIActive(false);
	UE_LOG(LogTndaFighter, Log, TEXT("Battle HUD: returning to entry"));
	Flow->AbortPreparation(GetWorld(), true);
}

void AFightingPlayerController::ShowPauseMenu()
{
	if (MessageLayer.IsValid() || PauseLayer.IsValid() || !BattleHUD || !BattleHUDSource.IsValid() || !IsFightingCameraActive()) { return; }
	const UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
	if (Flow && (Flow->IsStageTravelPending() || Flow->IsFailurePresented())) { return; }
#if !UE_BUILD_SHIPPING
	// 逐格尚未收尾時不讓其下一幀改寫選單的暫停狀態。
	if (bDebugStepInProgress) { return; }
#endif
	UTndaUILayerStack* Stack = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UTndaUILayerStack>() : nullptr;
	if (!Stack) { return; }
	bPauseMenuOwnsWorldPause = !GetWorld()->IsPaused();
	if (bPauseMenuOwnsWorldPause && !SetPause(true)) { bPauseMenuOwnsWorldPause = false; return; }
	// 先顯示但不移除舊焦點，Push 才能快照原選取並立即聚焦可見的〈離開〉。
	if (!BattleHUD->SetPauseMenuVisible(true))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Battle HUD pause widgets are not configured."));
		ClosePauseMenu();
		return;
	}
	PauseLayer = Stack->Push({BattleHUD->GetResumeButton(), BattleHUD, true, TEXT("BattlePause"), true});
	if (!PauseLayer.IsValid()) { ClosePauseMenu(); return; }
	if (PlayerInput) { PlayerInput->FlushPressedKeys(); }
	PlayUiSound(true);
	UE_LOG(LogTndaFighter, Log, TEXT("Pause menu: opened, stage1 paused"));
}

void AFightingPlayerController::HandleHUDSelectionChanged()
{
	if (!bUiSoundsEnabled || !BattleHUD || (!PauseLayer.IsActive() && !ResultLayer.IsActive())) { return; }
	if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>())
	{
		if (UAudioComponent* Audio = Flow->PlayMenuItemChange())
		{
			UiAudioComponents.RemoveAll([](const TWeakObjectPtr<UAudioComponent>& Item) { return !Item.IsValid(); });
			UiAudioComponents.Add(Audio);
		}
	}
}

void AFightingPlayerController::HandleResumeRequested()
{
	if (!PauseLayer.IsActive()) { return; }
	ClosePauseMenu();
	PlayUiSound(false);
}

void AFightingPlayerController::ClosePauseMenu()
{
	if (BattleHUD) { BattleHUD->SetPauseMenuVisible(false); }
	// 外部清空使 handle 失效仍須解除本 Controller 取得的 World 暫停。
	if (bPauseMenuOwnsWorldPause) { SetPause(false); }
	bPauseMenuOwnsWorldPause = false;
	if (PauseLayer.IsValid())
	{
		if (PlayerInput) { PlayerInput->FlushPressedKeys(); }
		GetLocalPlayer()->GetSubsystem<UTndaUILayerStack>()->Pop(PauseLayer);
		UE_LOG(LogTndaFighter, Log, TEXT("Pause menu: closed"));
	}
	PauseLayer = {};
}

bool AFightingPlayerController::ShowSystemMessageBox(const FText& Title, const FText& Message, FSystemMessageConfirmed Confirmed)
{
	if (!IsLocalPlayerController() || !SystemMessageBoxClass || !GetLocalPlayer()) { return false; }
	UTndaUILayerStack* Stack = GetLocalPlayer()->GetSubsystem<UTndaUILayerStack>();
	if (!Stack) { return false; }
	const FTndaUILayerHandle NewLayer = Stack->ShowMessage(SystemMessageBoxClass, Title, Message,
		[WeakThis = TWeakObjectPtr<AFightingPlayerController>(this), Confirmed]()
		{
			if (AFightingPlayerController* Controller = WeakThis.Get())
			{
				Controller->MessageLayer = {};
				if (Controller->PlayerInput) { Controller->PlayerInput->FlushPressedKeys(); }
				Controller->PlayUiSound(false);
				Confirmed.ExecuteIfBound();
			}
		}, TEXT("BattleMessage"));
	// 拒絕請求不能覆蓋仍有效的憑證，否則 EndPlay 無法清理原視窗。
	if (!NewLayer.IsValid()) { return false; }
	MessageLayer = NewLayer;
	if (PlayerInput) { PlayerInput->FlushPressedKeys(); }
	PlayUiSound(true);
	return true;
}

void AFightingPlayerController::PlayUiSound(bool bPopup, bool bPersistAcrossLevelTransition)
{
	if (!bUiSoundsEnabled) { return; }
	const AFightingGameMode* Mode = BattleHUDSource.Get();
	const UFightingFeedbackSettings* Settings = IsValid(Mode) ? Mode->GetFeedbackSettings() : nullptr;
	const FFightingUiSoundSelection Selection = IsValid(Settings) ? Settings->ResolveUiSound(bPopup) : FFightingUiSoundSelection();
	if (!IsValid(Selection.Sound))
	{
		const FName Key = bPopup ? TEXT("UiPopSound") : TEXT("UiClickSound");
		if (!MissingUiSoundWarnings.Contains(Key))
		{
			MissingUiSoundWarnings.Add(Key);
			UE_LOG(LogTndaFighter, Warning, TEXT("UI sound missing asset: kind=%s settings=%s"),
				*Key.ToString(), *GetPathNameSafe(Settings));
		}
		return;
	}
	const UObject* AudioContext = bPersistAcrossLevelTransition ? static_cast<const UObject*>(GetGameInstance()) : this;
	UAudioComponent* Audio = UGameplayStatics::CreateSound2D(
		AudioContext, Selection.Sound,
		FMath::Max(0.0f, Selection.Volume), FMath::Max(0.01f, Selection.Pitch), 0.0f, nullptr,
		bPersistAcrossLevelTransition, true);
	if (!IsValid(Audio)) { return; }
	Audio->SetUISound(true);
	// Controller EndPlay 會停止一般 UI 聲；離場 click 交給跨關卡 AudioComponent 自動播畢銷毀。
	if (!bPersistAcrossLevelTransition)
	{
		UiAudioComponents.RemoveAll([](const TWeakObjectPtr<UAudioComponent>& Item) { return !Item.IsValid(); });
		UiAudioComponents.Add(Audio);
	}
	Audio->Play();
	UE_LOG(LogTndaFighter, Log, TEXT("UI sound played: kind=%s sound=%s persist=%d"),
		bPopup ? TEXT("Pop") : TEXT("Click"), *GetNameSafe(Selection.Sound), bPersistAcrossLevelTransition);
}

void AFightingPlayerController::StopUiSounds()
{
	for (const TWeakObjectPtr<UAudioComponent>& Audio : UiAudioComponents)
	{
		if (Audio.IsValid()) { Audio->Stop(); }
	}
	UiAudioComponents.Reset();
}

void AFightingPlayerController::SetUiSoundsEnabled(bool bEnabled)
{
	bUiSoundsEnabled = bEnabled;
	if (!bEnabled) { StopUiSounds(); }
}

void AFightingPlayerController::CloseSystemMessageBox()
{
	if (MessageLayer.IsValid() && GetLocalPlayer())
	{
		GetLocalPlayer()->GetSubsystem<UTndaUILayerStack>()->Pop(MessageLayer);
	}
	MessageLayer = {};
}

void AFightingPlayerController::SetResultUIActive(bool bActive)
{
	if (ResultLayer.IsValid() == bActive) { return; }
	UTndaUILayerStack* Stack = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UTndaUILayerStack>() : nullptr;
	if (!Stack) { return; }
	if (PlayerInput) { PlayerInput->FlushPressedKeys(); }
	if (bActive)
	{
		ResultLayer = Stack->Push({BattleHUD->GetRematchButton(), BattleHUD, true, TEXT("BattleResult")});
	}
	else
	{
		CloseSystemMessageBox();
		ClosePauseMenu();
		Stack->Pop(ResultLayer);
		ResultLayer = {};
	}
}

#if !UE_BUILD_SHIPPING
bool AFightingPlayerController::PlayFeedbackPreview(FName Kind, int32 AttackIndex)
{
	AFightingGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
	const UFightingFeedbackSettings* Settings = IsValid(Mode) ? Mode->GetFeedbackSettings() : nullptr;
	if (!IsValid(Settings) || !IsLocalPlayerController())
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("FeedbackPreview unavailable: no local controller or feedback settings."));
		return false;
	}
	const bool bAttack = Kind == TEXT("hit") || Kind == TEXT("block") || Kind == TEXT("trail");
	if ((bAttack && (!Settings->AttackSounds.IsValidIndex(AttackIndex)
		|| !IsValid(Settings->AttackSounds[AttackIndex].Montage))) || (!bAttack && Kind != TEXT("landing")))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("FeedbackPreview invalid attack mapping: kind=%s index=%d"),
			*Kind.ToString(), AttackIndex + 1);
		return false;
	}
	if (bAttack)
	{
		const UAnimMontage* Montage = Settings->AttackSounds[AttackIndex].Montage;
		if (Kind == TEXT("trail") && !IsValid(Settings->FindAttackTrail(Montage)))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("FeedbackPreview missing trail: attack=%d"), AttackIndex + 1);
			return false;
		}
		if (Kind == TEXT("hit") || Kind == TEXT("block"))
		{
			FFightingCombatFeedback Feedback;
			Feedback.AttackMontage = const_cast<UAnimMontage*>(Montage);
			Feedback.Kind = Kind == TEXT("block") ? EFightingContactFeedbackKind::Block : EFightingContactFeedbackKind::Hit;
			const FFightingFeedbackSelection Selection = Settings->ResolveHitFeedback(Feedback);
			if (!IsValid(Selection.AttackSound.Get()) && !IsValid(Selection.HurtSound.Get()) && !IsValid(Selection.HitEffect.Get()))
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("FeedbackPreview has no assets: kind=%s attack=%d"),
					*Kind.ToString(), AttackIndex + 1);
				return false;
			}
		}
	}
	else
	{
		const FFightingLandingFeedbackSelection Selection = Settings->ResolveLandingFeedback();
		if (!IsValid(Selection.Sound.Get()) && !IsValid(Selection.DustEffect.Get()) && !IsValid(Selection.RingEffect.Get()))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("FeedbackPreview has no landing assets."));
			return false;
		}
	}
	const APawn* PreviewPawn = GetPawn();
	if (!IsValid(PlayerCameraManager) && !IsValid(PreviewPawn))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("FeedbackPreview unavailable: no camera or player Pawn."));
		return false;
	}
	const FVector ViewOrigin = PlayerCameraManager ? PlayerCameraManager->GetCameraLocation() : PreviewPawn->GetActorLocation();
	const FVector ViewForward = PlayerCameraManager ? PlayerCameraManager->GetActorForwardVector() : PreviewPawn->GetActorForwardVector();
	FVector Position = ViewOrigin + ViewForward * 300.0f;
	if (Kind == TEXT("landing"))
	{
		FHitResult Floor;
		const FVector Start = Position + FVector(0.0f, 0.0f, 200.0f);
		const FVector End = Position - FVector(0.0f, 0.0f, 2000.0f);
		if (!GetWorld()->LineTraceSingleByChannel(Floor, Start, End, ECC_WorldStatic)
			|| Floor.ImpactNormal.Z < 0.7f)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("FeedbackPreview landing requires walkable ground below the camera."));
			return false;
		}
		Position = Floor.ImpactPoint;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AFightingFeedbackPreviewActor* NewPreview = GetWorld()->SpawnActor<AFightingFeedbackPreviewActor>(Position, FRotator::ZeroRotator, Params);
	if (!IsValid(NewPreview)) { return false; }
	if (!NewPreview->Start(Settings, Kind, AttackIndex))
	{
		NewPreview->Destroy();
		return false;
	}
	StopFeedbackPreview();
	FeedbackPreview = NewPreview;
	PreviewMatch = Mode->GetMatchState().Match;
	PreviewRound = Mode->GetRoundNumber();
	return true;
}

void AFightingPlayerController::StopFeedbackPreview()
{
	if (AFightingFeedbackPreviewActor* Preview = FeedbackPreview.Get())
	{
		UE_LOG(LogTndaFighter, Display, TEXT("FeedbackPreviewStop: actor=%s match=%d round=%d"),
			*Preview->GetName(), PreviewMatch, PreviewRound);
		Preview->Destroy();
	}
	FeedbackPreview.Reset();
}
#endif

void AFightingPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if !UE_BUILD_SHIPPING
	StopFeedbackPreview();
#endif
	StopUiSounds();
	CloseSystemMessageBox();
	ClosePauseMenu();
	UnbindBattleHUD();
	SetResultUIActive(false);
	if (BattleHUD) { BattleHUD->RemoveFromParent(); BattleHUD = nullptr; }
#if !UE_BUILD_SHIPPING
	RestoreDebugStepTimeStep();
#if !UE_BUILD_TEST
	if (AFightingGameMode* Mode = RoundTeachingSource.Get())
	{
		Mode->OnRoundResult.RemoveDynamic(this, &AFightingPlayerController::RetainRoundTeachingResult);
	}
	RoundTeachingSource.Reset();
	LatestTeachingResult = FFightingRoundResult();
	if (GEngine && bOwnsRoundTeachingMessage) { GEngine->RemoveOnScreenDebugMessage(RoundTeachingMessageKey); }
	bOwnsRoundTeachingMessage = false;
#endif
#endif
	Super::EndPlay(EndPlayReason);
}

void AFightingPlayerController::RetainRoundTeachingResult(FFightingRoundResult Result)
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	if (Result.bValid) { LatestTeachingResult = Result; }
#endif
}

FString AFightingPlayerController::GetRoundTeachingDebugText(FString& DisplayState) const
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	DisplayState = TEXT("Unavailable");
	const UWorld* World = GetWorld();
	const AFightingGameMode* Mode = IsValid(World) && World->IsGameWorld() ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
	if (!IsLocalPlayerController() || !IsValid(Mode) || UGameplayStatics::GetPlayerController(World, 0) != this) { return FString(); }
	DisplayState = !bShowRoundDebug ? TEXT("Off") : TeachingGameWorldCount() > 1 ? TEXT("MultiWorld")
		: !GEngine || !GAreScreenMessagesEnabled || !GEngine->bEnableOnScreenDebugMessages || !GEngine->bEnableOnScreenDebugMessagesDisplay
		? TEXT("GlobalMessagesOff") : TEXT("Visible");
	const EFightingRoundState Phase = Mode->GetRoundState();
	const TCHAR* Label = TEXT("不可用 n/a");
	const TCHAR* WaitLabel = TEXT("流程等待：不適用 n/a");
	switch (Phase)
	{
	case EFightingRoundState::Preparing: Label = TEXT("準備中 Preparing"); WaitLabel = TEXT("等待就緒／站穩；準備逾時剩餘"); break;
	case EFightingRoundState::Ready: Label = TEXT("開戰倒數 Ready"); WaitLabel = TEXT("距離開戰"); break;
	case EFightingRoundState::Fight: Label = TEXT("戰鬥中 Fight"); break;
	case EFightingRoundState::RoundOver: Label = TEXT("回合結束 RoundOver"); WaitLabel = TEXT("距離重設"); break;
	}
	FString Wait = WaitLabel;
	if (Mode->IsRoundResetPending())
	{
		Wait = TEXT("重設已受理，等待下一幀");
	}
	else if (Phase != EFightingRoundState::Fight)
	{
		const float Remaining = Mode->GetRoundWaitRemainingSeconds();
		Wait += Remaining >= 0 ? FString::Printf(TEXT(": %.2f 遊戲秒"), Remaining) : TEXT(": 不可用 n/a");
	}
	const AFightingCharacter* PlayerFighter = Cast<AFightingCharacter>(GetPawn());
	const FFightingRoundTimer Timer = Mode->GetRoundTimer();
	const FString Countdown = Timer.bResetPending ? TEXT("戰鬥倒數：重設待處理 n/a") : Timer.bValid
		? FString::Printf(TEXT("戰鬥倒數：%.0f 秒%s"), FMath::CeilToDouble(Timer.RemainingSeconds),
			Timer.State == EFightingRoundState::RoundOver ? TEXT("（凍結）") : TEXT("")) : TEXT("戰鬥倒數：尚未開始 n/a");
	const AFightingCharacter* Cpu = IsValid(PlayerFighter) ? PlayerFighter->GetOpponent() : nullptr;
	FString Time = FString::Printf(TEXT("時間 ×%s"), *FString::SanitizeFloat(UGameplayStatics::GetGlobalTimeDilation(this)));
	if (World->IsPaused()) { Time += FString::Printf(TEXT("｜暫停 PAUSED｜逐格 %d"), DebugStepCount); }
	FString ResultText = TEXT("尚無正式結果");
	FString ResultHealth = TEXT("結算 HP：不適用 n/a");
	if (LatestTeachingResult.bValid)
	{
		const FFightingRoundResult& Result = LatestTeachingResult;
		const TCHAR* Winner = Result.bDraw ? TEXT("平手 Draw") : Result.Winner == EFightingRoundWinner::Player ? TEXT("勝方 1P") : TEXT("勝方 CPU");
		ResultText = FString::Printf(TEXT("最近已結算 R%d：%s｜%s"), Result.Round, Winner, TeachingRoundReason(Result.Reason));
		ResultHealth = FString::Printf(TEXT("結算 HP：1P %d［%s］；CPU %d［%s］｜剩餘 %.3f 秒"), Result.PlayerHealth,
			TeachingKnockOutCause(Result.PlayerCause), Result.CpuHealth, TeachingKnockOutCause(Result.CpuCause), Result.RemainingSeconds);
	}
	return FString::Printf(TEXT("回合 R%d｜%s\n%s｜%s\n%s；%s\n%s\n%s\n%s"),
		Mode->GetRoundNumber(), Label, *Countdown, *Wait, *TeachingFighter(TEXT("1P"), PlayerFighter), *TeachingFighter(TEXT("CPU"), Cpu), *ResultText, *ResultHealth, *Time);
#else
	DisplayState = TEXT("Unsupported");
	return FString();
#endif
}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
void AFightingPlayerController::ObserveRoundTeachingResult()
{
	if (!IsLocalPlayerController()) { return; }
	AFightingGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
	if (Mode == RoundTeachingSource.Get()) { return; }
	if (AFightingGameMode* Previous = RoundTeachingSource.Get())
	{
		Previous->OnRoundResult.RemoveDynamic(this, &AFightingPlayerController::RetainRoundTeachingResult);
	}
	LatestTeachingResult = FFightingRoundResult();
	RoundTeachingSource = Mode;
	if (IsValid(Mode))
	{
		Mode->OnRoundResult.AddUniqueDynamic(this, &AFightingPlayerController::RetainRoundTeachingResult);
		// 中途接上時只接受仍有效的正式結果，不能以當前角色終態填一筆。
		RetainRoundTeachingResult(Mode->GetLatestRoundResult());
	}
}

void AFightingPlayerController::SetRoundDebugEnabled(bool bEnabled)
{
	bShowRoundDebug = bEnabled;
	UpdateRoundTeachingDebug();
}

void AFightingPlayerController::UpdateRoundTeachingDebug()
{
	// 觀察先於繪製開關；off 期間的新正式結果仍取代副本。
	ObserveRoundTeachingResult();
	if (!GEngine) { return; }
	FString State;
	const FString Text = GetRoundTeachingDebugText(State);
	if (State != LastRoundTeachingDisplayState)
	{
		UE_LOG(LogTndaFighter, Display, TEXT("Round teaching display [%s]: %s"), *GetNameSafe(GetWorld()), *State);
		LastRoundTeachingDisplayState = State;
	}
	if (State != TEXT("Visible"))
	{
		if (bOwnsRoundTeachingMessage) { GEngine->RemoveOnScreenDebugMessage(RoundTeachingMessageKey); }
		bOwnsRoundTeachingMessage = false;
		return;
	}
	const AFightingGameMode* Mode = GetWorld()->GetAuthGameMode<AFightingGameMode>();
	const FColor Color = Mode->GetRoundState() == EFightingRoundState::Fight ? FColor::Green
		: Mode->GetRoundState() == EFightingRoundState::RoundOver ? FColor::Cyan : FColor::Yellow;
	// 每次可用的 Controller Tick 重設此訊息的遊戲秒期限，長暫停仍由更新維持。
	GEngine->AddOnScreenDebugMessage(RoundTeachingMessageKey, 1.0f, Color, Text, false, FVector2D(1.5f, 1.5f));
	bOwnsRoundTeachingMessage = true;
}
#endif

UInputMappingContext* AFightingPlayerController::MakeVersusMappingContext(UInputMappingContext* Source)
{
	if (!IsValid(Source)) { return Source; }
	// 以本 Controller 為 Outer 複製，生命週期跟著本局；不寫回資產，也不影響其他 World。
	UInputMappingContext* Copy = DuplicateObject<UInputMappingContext>(Source, this);
	const FKey ArrowKeys[] = {EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right};
	// 先收集再移除，避免邊走訪邊修改同一份 Mapping 陣列。
	TArray<TPair<const UInputAction*, FKey>> Removals;
	for (const FEnhancedActionKeyMapping& Mapping : Copy->GetMappings())
	{
		for (const FKey& Key : ArrowKeys)
		{
			if (Mapping.Key == Key) { Removals.Emplace(Mapping.Action, Key); }
		}
	}
	for (const TPair<const UInputAction*, FKey>& Removal : Removals) { Copy->UnmapKey(Removal.Key, Removal.Value); }
	UE_LOG(LogTndaFighter, Log, TEXT("Versus input: removed %d arrow-key mappings from %s for 1P"), Removals.Num(), *GetNameSafe(Source));
	VersusMappingContexts.Add(Copy);
	return Copy;
}

void AFightingPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (IsLocalPlayerController() && InputComponent)
	{
		InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AFightingPlayerController::ShowPauseMenu).bExecuteWhenPaused = true;
	}

	// Enhanced Input Subsystem 隸屬 LocalPlayer；遠端 Controller 沒有本機輸入，不應掛載 IMC。
	if (IsLocalPlayerController())
	{
		// 所有預設 Context 使用相同優先權；衝突規則交由各 Mapping Context 的設定處理。
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			// 雙人對戰時方向鍵讓給 2P：加入執行期複製的 Context 並移除方向鍵，不修改 IMC_Combat 資產本身，
			// 所以單人與挑戰模式（新的 stage1 World、新的 Controller）仍使用原 Context，1P 可用方向鍵。
			const AFightingGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
			const bool bVersus = Mode && Mode->IsVersusMatch();
			for (UInputMappingContext* CurrentContext : DefaultMappingContexts)
			{
				Subsystem->AddMappingContext(bVersus ? MakeVersusMappingContext(CurrentContext) : CurrentContext, 0);
			}
		}
	}

#if !UE_BUILD_SHIPPING
	// 除錯熱鍵以 C++ 直接綁鍵而非 Input Action，Shipping 才能靠編譯條件整段排除、不留資產。
	// 綁在 Controller：暫停與時間倍率屬於 World，不隨角色 KnockedOut／Victory 停止輸入。
	// bExecuteWhenPaused 必須開啟，否則暫停後收不到按鍵，永遠無法恢復。
	if (IsLocalPlayerController() && InputComponent)
	{
		InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AFightingPlayerController::ToggleDebugPause).bExecuteWhenPaused = true;
		InputComponent->BindKey(EKeys::Add, IE_Pressed, this, &AFightingPlayerController::IncreaseDebugTimeScale).bExecuteWhenPaused = true;
		InputComponent->BindKey(EKeys::Subtract, IE_Pressed, this, &AFightingPlayerController::DecreaseDebugTimeScale).bExecuteWhenPaused = true;
		// 只綁 Pressed：按住時的鍵盤重複送的是 Repeat，不會連續逐格。
		InputComponent->BindKey(EKeys::Decimal, IE_Pressed, this, &AFightingPlayerController::StepDebugFrame).bExecuteWhenPaused = true;
		InputComponent->BindKey(EKeys::F12, IE_Pressed, this, &AFightingPlayerController::ToggleCombatDebugHotkey).bExecuteWhenPaused = true;
		InputComponent->BindKey(EKeys::F11, IE_Pressed, this, &AFightingPlayerController::ToggleCameraDebugHotkey).bExecuteWhenPaused = true;
	}
#endif
}

#if !UE_BUILD_SHIPPING
FString AFightingPlayerController::GetDebugTimeText() const
{
	const UWorld* World = GetWorld();
	// 不用固定兩位小數：最低檔 0.125 會被印成 0.12，看起來像另一個倍率。
	FString Text = FString::Printf(TEXT("Time x%s"), *FString::SanitizeFloat(UGameplayStatics::GetGlobalTimeDilation(this)));
	if (IsValid(World) && World->IsPaused())
	{
		Text += FString::Printf(TEXT(" | PAUSED | Step %d"), DebugStepCount);
	}
	return Text;
}

void AFightingPlayerController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	// World 在每幀開頭決定本幀是否暫停，因此在逐格那一幀中途重新暫停，不會截斷其他 Actor 本幀的 Tick。
	if (bDebugStepInProgress && GFrameCounter > DebugStepStartFrame)
	{
		RestoreDebugStepTimeStep();
		// 逐格按下後、下一幀開始前又被暫停（同幀按 Space 或 Console pause）時，本幀其實沒有前進，不計格數。
		if (World->IsPaused())
		{
			ReportDebugTime(TEXT("Step cancelled"));
#if !UE_BUILD_TEST
			UpdateRoundTeachingDebug();
#endif
			return;
		}
		SetPause(true);
		++DebugStepCount;
		ReportDebugTime(*FString::Printf(TEXT("Step (world %.4f s)"), World->GetTimeSeconds()));
	}
	else if (!bDebugStepInProgress && !World->IsPaused())
	{
		// 任何方式恢復執行（Space、Console pause）都結束這次暫停的逐格計數。
		DebugStepCount = 0;
	}
#if !UE_BUILD_TEST
	UpdateRoundTeachingDebug();
#endif
}

void AFightingPlayerController::StepDebugFrame()
{
	const UWorld* World = GetWorld();
	if (!IsValid(World) || bDebugStepInProgress)
	{
		return;
	}
	if (!World->IsPaused())
	{
		SetPause(true);
		ReportDebugTime(TEXT("Step"));
		return;
	}

	AWorldSettings* Settings = World->GetWorldSettings();
	if (!IsValid(Settings))
	{
		return;
	}
	// UWorld::Tick 以 FixupDeltaSeconds 把已乘倍率的幀時間夾在 [Min, Max]UndilatedFrameTime × 倍率；
	// 兩端都設成 1/60 ÷ 倍率，不論實際 FPS，該幀遊戲時間都剛好是一個設計幀。
	// 不用 FApp 固定時間步長：UE 5.8 的 FAppTime 經 TaskGraph 繼承式上下文傳遞，在 Tick 內還原會被外層快照蓋回，
	// 導致固定步長殘留、整個 Editor 程序持續加速。
	SavedMinUndilatedFrameTime = Settings->MinUndilatedFrameTime;
	SavedMaxUndilatedFrameTime = Settings->MaxUndilatedFrameTime;
	const float StepUndilatedSeconds = DebugStepGameSeconds / FMath::Max(Settings->GetEffectiveTimeDilation(), KINDA_SMALL_NUMBER);
	Settings->MinUndilatedFrameTime = StepUndilatedSeconds;
	Settings->MaxUndilatedFrameTime = StepUndilatedSeconds;
	bDebugStepInProgress = true;
	DebugStepStartFrame = GFrameCounter;
	if (!SetPause(false))
	{
		RestoreDebugStepTimeStep();
		UE_LOG(LogTndaFighter, Warning, TEXT("Debug hotkey Step failed: the game mode refused to unpause."));
	}
}

void AFightingPlayerController::ToggleCombatDebugHotkey()
{
	if (!IsInputKeyDown(EKeys::RightControl) || IsInputKeyDown(EKeys::LeftControl))
	{
		return;
	}
	UWorld* World = GetWorld();
	const AFightingPlayerCharacter* PlayerCharacter = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
	if (!GEngine)
	{
		return;
	}
	if (!IsValid(PlayerCharacter))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Debug hotkey CombatDebug failed: player 0 is not a valid AFightingPlayerCharacter."));
		return;
	}
	// 走既有 Console 指令，雙方 Combat Trace 同步與 Log 都由同一條路徑處理。
	const TCHAR* Next = PlayerCharacter->bShowCombatDebug ? TEXT("off") : TEXT("on");
	GEngine->Exec(World, *FString::Printf(TEXT("tnda.Debug.ShowCombatDebug %s"), Next));
	const FString Text = FString::Printf(TEXT("Combat Debug %s"), Next);
	UE_LOG(LogTndaFighter, Display, TEXT("Debug hotkey CombatDebug: %s"), *Text);
	GEngine->AddOnScreenDebugMessage(DebugTimeMessageKey, 2.0f, FColor::Cyan, Text);
}

void AFightingPlayerController::ToggleCameraDebugHotkey()
{
	if (!IsInputKeyDown(EKeys::RightControl) || IsInputKeyDown(EKeys::LeftControl))
	{
		return;
	}
	UWorld* World = GetWorld();
	const AFightingPlayerCharacter* PlayerCharacter = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
	if (!GEngine)
	{
		return;
	}
	if (!IsValid(PlayerCharacter))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Debug hotkey CameraDebug failed: player 0 is not a valid AFightingPlayerCharacter."));
		return;
	}
	const TCHAR* Next = PlayerCharacter->bShowCameraDebug ? TEXT("off") : TEXT("on");
	GEngine->Exec(World, *FString::Printf(TEXT("tnda.Debug.ShowCameraDebug %s"), Next));
	const FString Text = FString::Printf(TEXT("Camera Debug %s"), Next);
	UE_LOG(LogTndaFighter, Display, TEXT("Debug hotkey CameraDebug: %s"), *Text);
	GEngine->AddOnScreenDebugMessage(DebugTimeMessageKey, 2.0f, FColor::Cyan, Text);
}

void AFightingPlayerController::RestoreDebugStepTimeStep()
{
	if (!bDebugStepInProgress)
	{
		return;
	}
	bDebugStepInProgress = false;
	const UWorld* World = GetWorld();
	if (AWorldSettings* Settings = IsValid(World) ? World->GetWorldSettings() : nullptr)
	{
		Settings->MinUndilatedFrameTime = SavedMinUndilatedFrameTime;
		Settings->MaxUndilatedFrameTime = SavedMaxUndilatedFrameTime;
	}
}

void AFightingPlayerController::ToggleDebugPause()
{
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	SetPause(!World->IsPaused());
	ReportDebugTime(TEXT("Pause"));
}

void AFightingPlayerController::IncreaseDebugTimeScale()
{
	StepDebugTimeScale(1);
}

void AFightingPlayerController::DecreaseDebugTimeScale()
{
	StepDebugTimeScale(-1);
}

void AFightingPlayerController::StepDebugTimeScale(int32 Direction)
{
	// 檔位成倍數排列，以 log2 距離找最近檔位，讓 0.3 對齊 ×0.25 而非只看線性差。
	const float Current = FMath::Max(UGameplayStatics::GetGlobalTimeDilation(this), KINDA_SMALL_NUMBER);
	int32 Nearest = 0;
	for (int32 Index = 1; Index < UE_ARRAY_COUNT(DebugTimeScales); ++Index)
	{
		if (FMath::Abs(FMath::Log2(Current / DebugTimeScales[Index])) < FMath::Abs(FMath::Log2(Current / DebugTimeScales[Nearest])))
		{
			Nearest = Index;
		}
	}
	const int32 Target = FMath::Clamp(Nearest + Direction, 0, static_cast<int32>(UE_ARRAY_COUNT(DebugTimeScales)) - 1);
	UGameplayStatics::SetGlobalTimeDilation(this, DebugTimeScales[Target]);
	ReportDebugTime(Direction > 0 ? TEXT("Faster") : TEXT("Slower"));
}

void AFightingPlayerController::ReportDebugTime(const TCHAR* Action) const
{
	const FString Text = GetDebugTimeText();
	UE_LOG(LogTndaFighter, Display, TEXT("Debug hotkey %s: %s"), Action, *Text);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(DebugTimeMessageKey, 2.0f, FColor::Cyan, Text);
	}
}
#endif

bool AFightingPlayerController::IsFightingCameraActive() const
{
	return IsValid(Cast<AFightingCameraActor>(GetViewTarget()));
}

bool AFightingPlayerController::GetFightingCameraRotation(FRotator& OutRotation) const
{
	// 以實際 View Target 為準，避免保存一份可能與目前視角不同步的相機參照。
	const AFightingCameraActor* FightingCamera = Cast<AFightingCameraActor>(GetViewTarget());
	if (!IsValid(FightingCamera))
	{
		return false;
	}

	OutRotation = FightingCamera->GetViewRotation();
	return true;
}
