// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingCpuCharacter.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "FightingCpuController.h"
#include "FightingGameMode.h"
#include "FightingPlayerCharacter.h"
#include "FightingPlayerController.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Components/WidgetComponent.h"
#include "Engine/DamageEvents.h"
#include "TimerManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "DataTable/TndaCommandReader.h"
#include "TndaFighter.h"
#include "Engine/World.h"

AFightingCpuCharacter::AFightingCpuCharacter()
{
	// 測試模式需要在沒有 AI Controller 的 CPU 上消耗 AddMovementInput。
	PrimaryActorTick.bCanEverTick = true;
	GetCharacterMovement()->bRunPhysicsWithNoController = true;
	// 仲裁、StateTree、Movement 依序執行；保留預設的 Movement-before-owner 會形成相依循環。
	GetCharacterMovement()->bTickBeforeOwner = false;
	GetCharacterMovement()->AddTickPrerequisiteActor(this);

	// Blueprint 子類可指定專案 Controller 子類；原生與 Blueprint 不各建一份決策元件。
	AIControllerClass = AFightingCpuController::StaticClass();

	// 接管不代表就緒；StateTree 等 GameMode 完成配對與開場定位才啟動。
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// Actor Yaw 由 AFightingCharacter 對手面向統一控制，不直接複製 Controller 旋轉。
	bUseControllerRotationYaw = false;


	// 對齊玩家角色的膠囊尺寸，維持雙方接觸與出生高度的一致基準。
	GetCapsuleComponent()->InitCapsuleSize(35.0f, 90.0f);

	// AI 恢復後也不能讓 MovementComponent 與共同對手面向競爭 Actor Yaw。
	GetCharacterMovement()->bUseControllerDesiredRotation = false;
}

void AFightingCpuCharacter::Tick(float DeltaSeconds)
{
	// 先讓共同戰鬥 Tick 更新攻擊收尾與面向，控制仲裁才會使用本幀最新的行動資格。
	Super::Tick(DeltaSeconds);
	// 仲裁必須早於測試輸入：Editor 可直接修改 runtime 模式，這裡先停止 AI 並還原速度，
	// 後續 StateTree 與 Movement Tick 才不會混用正式接近和測試模式的輸入。
	if (AFightingCpuController* CpuController = Cast<AFightingCpuController>(GetController()))
	{
		CpuController->RefreshAIControl();
	}
	// 雙人模式由 2P 鍵盤取代 AI；Controller 仲裁已在上面以 Versus 原因停止 StateTree。
	if (IsVersusControlled())
	{
		UpdateVersusInput();
		return;
	}
	UpdateTestMovement();
}

bool AFightingCpuCharacter::IsVersusControlled() const
{
	const UWorld* World = GetWorld();
	const AFightingGameMode* Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
	return Mode && Mode->IsVersusMatch();
}

void AFightingCpuCharacter::UpdateVersusInput()
{
	// 0. 2P 與 1P 走路速度與手感必須一致：CPU 藍圖的移動參數是為 AI 調的（比 1P 快），
	//    雙人模式每幀以 1P 的地面移動參數為準，只改本局執行中的元件，不改 CPU 藍圖資產。
	const AFightingCharacter* Other = GetOpponent();
	UCharacterMovementComponent* OwnMovement = GetCharacterMovement();
	const UCharacterMovementComponent* OtherMovement = IsValid(Other) ? Other->GetCharacterMovement() : nullptr;
	if (OwnMovement && OtherMovement && OwnMovement->MaxWalkSpeed != OtherMovement->MaxWalkSpeed)
	{
		UE_LOG(LogTndaFighter, Log, TEXT("Versus movement: 2P walk speed %.0f -> %.0f (match 1P)"),
			OwnMovement->MaxWalkSpeed, OtherMovement->MaxWalkSpeed);
	}
	if (OwnMovement && OtherMovement)
	{
		OwnMovement->MaxWalkSpeed = OtherMovement->MaxWalkSpeed;
		OwnMovement->MaxAcceleration = OtherMovement->MaxAcceleration;
		OwnMovement->BrakingDecelerationWalking = OtherMovement->BrakingDecelerationWalking;
		OwnMovement->GroundFriction = OtherMovement->GroundFriction;
	}

	// 1. 兩人共用同一把鍵盤，所以讀的是本機 1P Controller 的按鍵狀態；2P 沒有自己的 Controller。
	APlayerController* KeyboardOwner = UGameplayStatics::GetPlayerController(this, 0);
	const bool bXDown = KeyboardOwner && KeyboardOwner->IsInputKeyDown(EKeys::NumPadOne);
	const bool bYDown = KeyboardOwner && KeyboardOwner->IsInputKeyDown(EKeys::NumPadTwo);
	const bool bXPressed = bXDown && !bVersusAttackXHeld;
	const bool bYPressed = bYDown && !bVersusAttackYHeld;
	bVersusAttackXHeld = bXDown;
	bVersusAttackYHeld = bYDown;
	if (!KeyboardOwner || !IsRoundFight())
	{
		VersusRelativeDirection = ERelativeDirection::Neutral;
		return;
	}

	// 2. ← → 為畫面左右、↑ ↓ 只作出招的 8／2 條件；相反鍵同時按住互相抵銷，與 1P 的軸值合成一致。
	const float MoveX = (KeyboardOwner->IsInputKeyDown(EKeys::Right) ? 1.0f : 0.0f) - (KeyboardOwner->IsInputKeyDown(EKeys::Left) ? 1.0f : 0.0f);
	const float MoveY = (KeyboardOwner->IsInputKeyDown(EKeys::Up) ? 1.0f : 0.0f) - (KeyboardOwner->IsInputKeyDown(EKeys::Down) ? 1.0f : 0.0f);

	// 3. 與 1P 共用格鬥攝影機的 Yaw 當「畫面右」；攝影機無效時退回 Controller 旋轉。
	FRotator CameraRotation = KeyboardOwner->GetControlRotation();
	if (const AFightingPlayerController* FightingController = Cast<AFightingPlayerController>(KeyboardOwner))
	{
		FightingController->GetFightingCameraRotation(CameraRotation);
	}
	const FVector ScreenRight = FRotationMatrix(FRotator(0.0f, CameraRotation.Yaw, 0.0f)).GetUnitAxis(EAxis::Y);
	FVector OpponentDirection;
	VersusRelativeDirection = TryGetOpponentDirection(OpponentDirection)
		? ClassifyRelativeDirection(ScreenRight * MoveX, OpponentDirection)
		: ERelativeDirection::Neutral;

	// 4. 只有可行動狀態（Neutral／Defending）才提交主動移動；攻擊、硬直與終態期間的方向只保留語意。
	if (MoveX != 0.0f && IsCombatStateActionable(GetCombatState()))
	{
		AddMovementInput(ScreenRight, MoveX);
	}

	// 5. 出招方向集合與 1P 的 SampleAttackDirections 相同：6／4 由相對方向決定，8／2 由 Y 軸決定。
	if (bXPressed || bYPressed)
	{
		TArray<int32> Directions;
		if (VersusRelativeDirection == ERelativeDirection::Forward6) { Directions.Add(6); }
		else if (VersusRelativeDirection == ERelativeDirection::Backward4) { Directions.Add(4); }
		if (MoveY > 0.0f) { Directions.Add(8); }
		else if (MoveY < 0.0f) { Directions.Add(2); }
		// 同幀兩鍵都按時以 X 為準，與 1P 兩個 Action 各自起招時由共用入口拒絕第二招的結果一致。
		SubmitCommand(bXPressed ? FName(TEXT("X")) : FName(TEXT("Y")), Directions);
	}
}

void AFightingCpuCharacter::UpdateTestMovement()
{
	// 攻擊包含完整淡出；解鎖後沿用既有模式，不停止 Tick 或重力。
	if (!IsInNormalGroundState() || !IsTestMovementEnabled())
	{
		return;
	}

	FVector DirectionToPlayer;
	// 每幀沿共同配對重新取方向；換邊後仍相對目前對手，不沿用上一幀的世界方向。
	if (!TryGetOpponentDirection(DirectionToPlayer))
	{
		return;
	}

	const bool bApproachesPlayer = TestMovementMode == EFightingCpuTestMovementMode::ApproachPlayerSlow
		|| TestMovementMode == EFightingCpuTestMovementMode::ApproachPlayerFast;
	const bool bSlowMovement = TestMovementMode == EFightingCpuTestMovementMode::ApproachPlayerSlow
		|| TestMovementMode == EFightingCpuTestMovementMode::RetreatFromPlayerSlow;
	// 慢速以輸入比例表達；最高速度使用仲裁時還原的原始基準，不另存一份測試速度。
	const float MovementScale = bSlowMovement ? 0.25f : 1.0f;
	// 這是 CPU 的主動測試意圖，因此必須使用 CharacterMovement 正常消耗的輸入路徑，讓動畫正確播放移動動作。
	AddMovementInput(bApproachesPlayer ? DirectionToPlayer : -DirectionToPlayer, MovementScale);
}

void AFightingCpuCharacter::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	// 在共同基底清理角色前，先讓 Controller 停止 Task 並放棄本角色的後續提交權限。
	if (AFightingCpuController* CpuController = Cast<AFightingCpuController>(GetController()))
	{
		CpuController->ReleaseAIControl(this, true);
	}
	Super::EndPlay(EndPlayReason);
}

void AFightingCpuCharacter::StartAIDefenseControl()
{
	ClearAIDefenseState(true);
}

void AFightingCpuCharacter::ClearAIDefenseState(bool bMarkCurrentSequenceSeen)
{
	const AFightingCharacter* Other = GetOpponent();
	LastObservedDefenseSequence = bMarkCurrentSequenceSeen && IsValid(Other)
		? Other->GetAttackSequenceSerial() : 0;
	TrackedDefenseSequence = 0;
	DefenseReadyAt = 0.0;
	AIDefensePhase = EFightingCpuDefensePhase::None;
	AIDefenseSequence = 0;
	AIDefenseRoll = -1.0f;
	AIDefenseRemaining = 0.0f;
}

void AFightingCpuCharacter::UpdateAIDefenseDecision(bool bEligible, float ReactionTime, float Chance)
{
	const AFightingCharacter* Other = GetOpponent();
	const uint64 CurrentSequence = IsValid(Other) ? Other->GetAttackSequenceSerial() : 0;
	const double Now = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0;
	// 首次觀察是不可回溯的事實；即使舊防禦仍在 Finishing 或 CPU 當下無資格，也要立即消耗新序列。
	const bool bObservedNewSequence = ConsumeNewDefenseSequence(LastObservedDefenseSequence, CurrentSequence);

	if (AIDefensePhase == EFightingCpuDefensePhase::Preparing)
	{
		if (CurrentSequence != TrackedDefenseSequence)
		{
			AIDefensePhase = EFightingCpuDefensePhase::Finishing;
			AIDefenseRemaining = 0.0f;
		}
		else
		{
			AIDefenseRemaining = FMath::Max(0.0, DefenseReadyAt - Now);
			if (AIDefenseRemaining <= 0.0f)
			{
				AIDefensePhase = EFightingCpuDefensePhase::Defending;
			}
		}
	}
	else if (AIDefensePhase == EFightingCpuDefensePhase::Defending && CurrentSequence != TrackedDefenseSequence)
	{
		AIDefensePhase = EFightingCpuDefensePhase::Finishing;
	}

	if (AIDefensePhase == EFightingCpuDefensePhase::Finishing)
	{
		// 準備受擊時還要等原序列與受擊反應都收尾；正式防禦則等最後一次 AM_Def 淡出。
		if (CurrentSequence != TrackedDefenseSequence && !IsInReaction())
		{
			AIDefensePhase = EFightingCpuDefensePhase::WaitPending;
			AIDefenseSequence = 0;
		}
		return;
	}
	if (AIDefensePhase == EFightingCpuDefensePhase::Preparing
		|| AIDefensePhase == EFightingCpuDefensePhase::Defending)
	{
		return;
	}

	if (!bObservedNewSequence)
	{
		return;
	}
	AIDefenseRoll = -1.0f;
	// 覆寫 on／off 期間不抽選；序列已在上方消耗，切回 Auto 只對下一個新序列生效，不補抽。
	if (!CanRollAIDefense(DefenseOverride, bEligible))
	{
		return;
	}
	AIDefenseRoll = AIRandom.FRand();
	if (!EvaluateDefenseRoll(AIDefenseRoll, Chance))
	{
		return;
	}

	TrackedDefenseSequence = CurrentSequence;
	AIDefenseSequence = static_cast<int64>(CurrentSequence);
	DefenseReadyAt = Now + ReactionTime;
	AIDefenseRemaining = ReactionTime;
	AIDefensePhase = ReactionTime <= 0.0f
		? EFightingCpuDefensePhase::Defending : EFightingCpuDefensePhase::Preparing;
	StopAIApproach();
	ReleaseAIAttackGroup();
}

void AFightingCpuCharacter::ConsumeAIDefenseWaitPending()
{
	if (AIDefensePhase == EFightingCpuDefensePhase::WaitPending)
	{
		AIDefensePhase = EFightingCpuDefensePhase::None;
		TrackedDefenseSequence = 0;
		DefenseReadyAt = 0.0;
		AIDefenseRemaining = 0.0f;
	}
}

EFightingDefenseSource AFightingCpuCharacter::ResolveDefenseIntent(EFightingCpuDefenseOverride Override, bool bAIDefending)
{
	switch (Override)
	{
	case EFightingCpuDefenseOverride::Forced: return EFightingDefenseSource::CpuForced;
	case EFightingCpuDefenseOverride::Disabled: return EFightingDefenseSource::None;
	default: return bAIDefending ? EFightingDefenseSource::CpuAI : EFightingDefenseSource::None;
	}
}

const TCHAR* AFightingCpuCharacter::GetDefenseOverrideName(EFightingCpuDefenseOverride Override)
{
	switch (Override)
	{
	case EFightingCpuDefenseOverride::Forced: return TEXT("on");
	case EFightingCpuDefenseOverride::Disabled: return TEXT("off");
	default: return TEXT("auto");
	}
}

EFightingDefenseSource AFightingCpuCharacter::EvaluateDefenseIntentAs(ECombatState AssumedState) const
{
	if (GetWorld() && !IsRoundFight()) { return EFightingDefenseSource::None; }
	// 雙人模式：2P 與 1P 使用完全相同的後退防禦資格（地面、可防禦狀態、方向為 4），不看 CPU 防禦覆寫與 AI 週期。
	if (IsVersusControlled())
	{
		const UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
		const bool bCanGuard = AFightingPlayerCharacter::EvaluateBackwardGuardEligibility(
			true, IsValid(MovementComponent) && MovementComponent->IsMovingOnGround(), AssumedState, VersusRelativeDirection);
		return bCanGuard ? EFightingDefenseSource::PlayerBackward : EFightingDefenseSource::None;
	}
	// KnockedOut／Victory 的防禦一律無效（規格 5）；其他狀態不看 AssumedState，覆寫 on 在 Attacking／Hitstun 中仍為防禦命中。
	if (IsCombatStateEnded(AssumedState))
	{
		return EFightingDefenseSource::None;
	}
	// 對手是唯一攻擊者；序列仍須相符，避免 Evaluator 尚未看到新序列的同一幀誤把新招當成已防禦的舊序列。
	const AFightingCharacter* Other = GetOpponent();
	const bool bAIDefending = IsAIDefending() && TrackedDefenseSequence != 0
		&& IsValid(Other) && Other->GetAttackSequenceSerial() == TrackedDefenseSequence;
	return ResolveDefenseIntent(DefenseOverride, bAIDefending);
}

void AFightingCpuCharacter::SetDefenseOverride(EFightingCpuDefenseOverride Override)
{
	if (DefenseOverride == Override)
	{
		return;
	}
	DefenseOverride = Override;
	// 只更新待機的 Neutral／Defending；硬直、反應 Montage 與已開始的 AI 週期都不動。
	UpdateDefendingState();
}

void AFightingCpuCharacter::OnHitResolved(EFightingDefenseSource DefenseSource, int32 Deducted)
{
	Super::OnHitResolved(DefenseSource, Deducted);
	if (AIDefensePhase == EFightingCpuDefensePhase::Preparing && DefenseSource == EFightingDefenseSource::None)
	{
		AIDefensePhase = EFightingCpuDefensePhase::Finishing;
		AIDefenseRemaining = 0.0f;
	}
}

void AFightingCpuCharacter::ApplyAIApproach(float Speed)
{
	// 1. Task 選中接近後仍重新檢查控制與行動資格，避免選擇到實際送輸入之間的變化漏過檢查。
	AFightingCpuController* CpuController = Cast<AFightingCpuController>(GetController());
	FVector Direction;
	if (!CpuController || !CpuController->IsAIEnabled() || !bMatchReady || IsTestMovementEnabled()
		|| !IsInNormalGroundState() || !FMath::IsFinite(Speed) || Speed <= 0.0f
		|| !TryGetOpponentDirection(Direction))
	{
		StopAIApproach();
		return;
	}
	// 2. 只在首次接管速度時保存原值；每幀覆寫都重新保存會把 AI 速度誤當成還原基準。
	if (!PreviousMaxWalkSpeed.IsSet()) { PreviousMaxWalkSpeed = GetCharacterMovement()->MaxWalkSpeed; }
	GetCharacterMovement()->MaxWalkSpeed = Speed;
	// 3. 輸入留給本幀稍後的 Movement 消耗，加速、碰撞及重力仍由共同移動流程處理。
	AddMovementInput(Direction);
}

void AFightingCpuCharacter::ResetRoundCombat()
{
	StopAIApproach();
	ReleaseAIAttackGroup();
	ClearAIDefenseState(false);
	AIStage = TEXT("RoundInactive");
	AIDistance = AIWaitRemaining = 0.0f;
	bAIInMeleeRange = false;
	AISelectedCommandId = NAME_None;
	Super::ResetRoundCombat();
}

void AFightingCpuCharacter::StopAIApproach()
{
	// 保存值同時代表 AI 曾接管移動；只在持有它時撤回輸入，避免重複清理吃掉測試模式的輸入。
	if (PreviousMaxWalkSpeed.IsSet())
	{
		ConsumeMovementInputVector();
		GetCharacterMovement()->MaxWalkSpeed = PreviousMaxWalkSpeed.GetValue();
		PreviousMaxWalkSpeed.Reset();
	}
	// 不把 Velocity 歸零：停止的是主動接近意圖，被動推擠、煞車與重力仍須正常運作。
}

FString AFightingCpuCharacter::GetAIDebugText() const
{
	// 控制層原因優先；只有 AI 可取得控制時，才補上參數或共同攻擊／空中資格的限制。
	const AFightingCpuController* CpuController = Cast<AFightingCpuController>(GetController());
	FName Reason = CpuController ? CpuController->GetAIControlBlockReason() : FName(TEXT("NotReady"));
	if (Reason.IsNone())
	{
		if (AIStage == TEXT("InvalidParameters")) { Reason = AIStage; }
		else if (!IsInNormalGroundState()) { Reason = TEXT("CannotAct"); }
	}
	// 停用時 Evaluator 不一定更新，因此畫面距離即時計算；不回寫近戰記憶或重啟決策。
	const AFightingCharacter* Other = GetOpponent();
	const float Distance = IsValid(Other) ? FVector::Dist2D(GetActorLocation(), Other->GetActorLocation()) : -1.0f;
	const FString DefensePhase = UEnum::GetDisplayValueAsText(AIDefensePhase).ToString();
	const FString Roll = AIDefenseRoll >= 0.0f ? FString::Printf(TEXT("%.3f"), AIDefenseRoll) : TEXT("none");
	// 第一行的 Intent 是 CPUAI 啟用意圖；防禦意圖另名 DefIntent 以免混淆，直接呼叫正式判定，與命中結算同一函式。
	return FString::Printf(TEXT("AI: %s | Intent %s | Distance %.1f cm | Near %s | ID %s | Wait %.3f s | Reason %s\n")
		TEXT("Defense %s | Observed %llu | Sequence %lld | Roll %s | Ready %.3f s | Override %s | DefIntent %s"),
		*AIStage.ToString(), CpuController && CpuController->IsAIEnabled() ? TEXT("on") : TEXT("off"),
		Distance, bAIInMeleeRange ? TEXT("yes") : TEXT("no"), *AISelectedCommandId.ToString(), AIWaitRemaining, *Reason.ToString(),
		*DefensePhase, LastObservedDefenseSequence, AIDefenseSequence, *Roll, AIDefenseRemaining,
		GetDefenseOverrideName(DefenseOverride), *GetDefenseSourceName(EvaluateDefenseIntent()));
}

EFightingCommandResult AFightingCpuCharacter::TryStartAIAttack()
{
	// 1. Task 重選只接回尚未結束的同一組；不得重送起手，也不得重設該組已用過的後續機會。
	if (IsAIAttackGroupActive()) { return EFightingCommandResult::Started; }
	// 2. 新起手須同時取得 AI 控制與共同正常資格；這些限制只屬於 AI，不改共用 SubmitCommand。
	const AFightingCpuController* CpuController = Cast<AFightingCpuController>(GetController());
	AISelectedCommandId = NAME_None;
	if (!CpuController || !CpuController->IsAIEnabled() || !bMatchReady || IsTestMovementEnabled()
		|| IsAIDefenseCycleActive()
		|| !IsInNormalGroundState() || !IsValid(GetOpponent()) || GetOpponent()->GetOpponent() != this)
	{
		return EFightingCommandResult::Rejected;
	}
	// 3. 決策當下才查最新資料。Reader 已完成 selector 仲裁與 ID 去重，對索引抽選即可維持等權。
	TArray<FTndaCommand> Candidates;
	if (!UTndaCommandReader::GetCommandCandidates(GetGameInstance(), Candidates) || Candidates.IsEmpty())
	{
		return EFightingCommandResult::Rejected;
	}
	const FTndaCommand& Selected = Candidates[AIRandom.RandRange(0, Candidates.Num() - 1)];
	AISelectedCommandId = FName(*FString::FromInt(Selected.Id));
	// 4. 只交出招式語意與最小方向集合，由玩家／CPU 共用入口再次驗證並開始正式播放。
	const TArray<int32> Directions = Selected.Direction == 0 ? TArray<int32>{} : TArray<int32>{Selected.Direction};
	const EFightingCommandResult Result = SubmitCommand(Selected.Attack, Directions);
	// 5. 成功播放才認領共同攻擊序列；後續交接與最後淡出沿用此身分，不拿招式 ID 當播放身分。
	if (Result == EFightingCommandResult::Started)
	{
		AIAttackSequence = GetAttackSequenceSerial();
		AIFollowupAttemptedCommandId.Reset();
	}
	return Result;
}

void AFightingCpuCharacter::TrySubmitAIFollowup()
{
	// 1. 每幀只觀察共同 Notify 公開的窗口；尚未開啟、已跨過整窗、本招已決策過或已放棄本組時都不補送。
	const AFightingCpuController* CpuController = Cast<AFightingCpuController>(GetController());
	if (!CpuController || !CpuController->IsAIEnabled() || IsTestMovementEnabled()
		|| !IsAIAttackGroupActive() || AIFollowupAttemptedCommandId == CurrentAttack.Id || !IsCommandPreorderOpen())
	{
		return;
	}
	// 2. 決策前先消耗本招的機會；沒有候選或提交 Rejected 也不重試。
	// SubmitCommand 可能當下 Started，或稍後消耗預約；接上的下一招 ID 不同，自然得到下一次機會。
	AIFollowupAttemptedCommandId = CurrentAttack.Id;
	// 3. 合法 ID 取自本招 Link 快照，候選內容則即時查最新表；集合外招式不能攔截選擇。
	TArray<FTndaCommand> Candidates;
	if (!UTndaCommandReader::GetCommandCandidates(GetGameInstance(), Candidates, &CurrentAttack.Link) || Candidates.IsEmpty()) { return; }
	const FTndaCommand& Selected = Candidates[AIRandom.RandRange(0, Candidates.Num() - 1)];
	AISelectedCommandId = FName(*FString::FromInt(Selected.Id));
	const TArray<int32> Directions = Selected.Direction == 0 ? TArray<int32>{} : TArray<int32>{Selected.Direction};
	// 4. 預約、即時交接、拒絕與後續過期都交給共同戰鬥流程；CPU 只記錄結果，不自行推進 Montage。
	const EFightingCommandResult Result = SubmitCommand(Selected.Attack, Directions);
	UE_LOG(LogTndaFighter, Verbose, TEXT("CPU followup: actor=%s sequence=%llu selected=%s result=%d time=%.6f"),
		*GetName(), AIAttackSequence, *AISelectedCommandId.ToString(), static_cast<int32>(Result), GetWorld()->GetTimeSeconds());
}
