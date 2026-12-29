// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingCharacter.h"
#include "FightingGameMode.h"

#include "Animation/AnimCompositeBase.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AnimTypes.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifyQueue.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SphereComponent.h"
#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaCommandReader.h"
#include "DataTable/TndaDamageReader.h"
#include "Engine/World.h"
#include "FightingContinuousHitDetection.h"
#include "FightingCpuCharacter.h"
#include "FightingFeedbackSettings.h"
#include "FightingDamageNotifyState.h"
#include "FightingHealthComponent.h"
#include "FightingPlayerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Math/RotationMatrix.h"
#include "Misc/MemStack.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "TndaFighter.h"
#include "TndaFighterActorTags.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
AFightingCharacter::FDebugHitResolved AFightingCharacter::OnDebugHitResolved;
#endif

namespace
{
	/** 小於或等於此水平距離時，雙方位置不足以產生穩定的新對手方向。 */
	constexpr float MinimumOpponentDirectionDistanceCm = 10.0f;

	/** 移動方向投影必須嚴格越過此值，才離開相對方向的中立區間。 */
	constexpr double RelativeDirectionDotThreshold = 0.1;

	/** 水平掃掠抬離目前高度的量，避免起跳與落地幀貼地的 Capsule 在平坦地面上誤判接觸；等於讓牆的有效高度少 5 cm。 */
	constexpr double AirborneSweepLiftCm = 5.0;

	/** 落地分開後視為到達目標的水平容差。 */
	constexpr double AirborneLandingToleranceCm = 1.0;

	/** 預判落點的縮放上下限：避免對手很遠時誇張飛行，或貼臉時幾乎原地落下。 */
	constexpr float AirborneLandingMinScale = 0.5f;
	constexpr float AirborneLandingMaxScale = 1.6f;

	/** 預判落點在 Capsule 半徑和之外再留的距離，避免浮點誤差剛好落在接觸邊界而觸發落地分開。 */
	constexpr float AirborneLandingMarginCm = 2.0f;

	/** 預判縮放每秒最多改變的量；對手在空中期間移動時平順跟隨，不讓水平位置一幀跳動。 */
	constexpr float AirborneLandingScaleRatePerSecond = 4.0f;

	/** 縮放變化超過此量才再記一次 Verbose Log。 */
	constexpr float AirborneLandingScaleLogStep = 0.05f;

	/** 連續命中每段最多跨過的 Montage 時間；以動畫時間而非 wall clock 決定。 */
	constexpr float ContinuousHitSampleInterval = 1.0f / 120.0f;

	/** 單一角色在一次動畫更新允許的最高分段數；超過時整批停止新增命中，不做部分結果。 */
	constexpr int32 MaxContinuousHitSegmentsPerUpdate = 256;

	/** 設計幀固定每秒 60；Damage 表的 Hitstun／Blockstun 以此換算成秒，不隨畫面更新率改變。 */
	constexpr float DesignFramesPerSecond = 60.0f;

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarContinuousHitUpdateBudget(
		TEXT("tnda.Debug.ContinuousHitUpdateBudget"), 256,
		TEXT("Development 測試覆寫單一攻擊者的連續判定分段預算（1～256）。"));
	TAutoConsoleVariable<int32> CVarContinuousHitStats(
		TEXT("tnda.Debug.ContinuousHitStats"), 0,
		TEXT("記錄每招姿勢建置及每次判定的耗時、分段與查詢數。"));

	/** `tnda.Debug.FighterOverlap` 啟用期間需精確還原的當次 PIE 膠囊狀態。 */
	struct FFighterOverlapState
	{
		/** 啟用指令時建立配對的玩家；只用於確認關閉指令仍作用於同一組角色。 */
		TWeakObjectPtr<AFightingPlayerCharacter> Player;

		/** 啟用指令時建立配對的 CPU；只用於確認關閉指令仍作用於同一組角色。 */
		TWeakObjectPtr<AFightingCpuCharacter> Cpu;

		/** 玩家膠囊弱參照，避免 PIE 結束後保存已銷毀元件。 */
		TWeakObjectPtr<UCapsuleComponent> PlayerCapsule;

		/** CPU 膠囊弱參照，避免 PIE 結束後保存已銷毀元件。 */
		TWeakObjectPtr<UCapsuleComponent> CpuCapsule;

		/** 指令開啟前玩家膠囊對 Pawn Channel 的精確回應。 */
		ECollisionResponse PlayerPawnResponse = ECR_Block;

		/** 指令開啟前 CPU 膠囊對 Pawn Channel 的精確回應。 */
		ECollisionResponse CpuPawnResponse = ECR_Block;
	};

	/** 判斷兩個直立膠囊的實際形狀是否仍相交，避免在重疊中恢復 Block。 */
	bool AreCapsulesOverlapping(const UCapsuleComponent& First, const UCapsuleComponent& Second)
	{
		// 1. 直立 Capsule 可視為「垂直線段加球半徑」；先分開計算中心的水平間距與內部線段的垂直間距。
		const FVector FirstLocation = First.GetComponentLocation();
		const FVector SecondLocation = Second.GetComponentLocation();
		const FVector2D HorizontalOffset(
			FirstLocation.X - SecondLocation.X,
			FirstLocation.Y - SecondLocation.Y);

		// 2. Capsule HalfHeight 包含端點半球，扣掉半徑才是內部線段的半長；使用縮放後尺寸吻合實際碰撞。
		const float FirstSegmentHalfLength = FMath::Max(
			First.GetScaledCapsuleHalfHeight() - First.GetScaledCapsuleRadius(),
			0.0f);
		const float SecondSegmentHalfLength = FMath::Max(
			Second.GetScaledCapsuleHalfHeight() - Second.GetScaledCapsuleRadius(),
			0.0f);
		const float VerticalGap = FMath::Max(
			FMath::Abs(FirstLocation.Z - SecondLocation.Z) - FirstSegmentHalfLength - SecondSegmentHalfLength,
			0.0f);
		// 3. 兩條垂直線段的最短距離平方，小於半徑和平方才算穿入；剛好相切不算重疊。
		// 這比只比水平距離更完整，角色高度不同時仍能判斷球形端部是否相交。
		const float RadiusSum = First.GetScaledCapsuleRadius() + Second.GetScaledCapsuleRadius();
		return HorizontalOffset.SizeSquared() + FMath::Square(VerticalGap) < FMath::Square(RadiusSum);
	}

	/** 註冊非 Shipping 換邊指令，並以 WorldCleanup 清除每次 PIE 保存的碰撞狀態。 */
	class FFighterOverlapConsoleCommand
	{
	public:
		/** 註冊 Console 指令與 WorldCleanup 回呼。 */
		FFighterOverlapConsoleCommand()
			: Command(
				TEXT("tnda.Debug.FighterOverlap"),
				TEXT("Temporarily allow the paired 1P and CPU to overlap. Usage: tnda.Debug.FighterOverlap on|1|off|0"),
				FConsoleCommandWithWorldAndArgsDelegate::CreateRaw(this, &FFighterOverlapConsoleCommand::Execute))
		{
			WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddRaw(
				this,
				&FFighterOverlapConsoleCommand::HandleWorldCleanup);
		}

		/** 模組卸載時解除全域 WorldCleanup 回呼。 */
		~FFighterOverlapConsoleCommand()
		{
			FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
		}

	private:
		/** 取得目前 World 中由 GameMode 建立的有效玩家／CPU 雙向配對。 */
		static bool TryGetFighterPair(
			UWorld* World,
			AFightingPlayerCharacter*& OutPlayer,
			AFightingCpuCharacter*& OutCpu,
			FString& OutFailureReason)
		{
			// 指令只能作用於遊戲 World；Editor 關卡中的角色不是這次對局的執行期配對。
			OutPlayer = nullptr;
			OutCpu = nullptr;
			if (!IsValid(World) || !World->IsGameWorld())
			{
				OutFailureReason = TEXT("the command requires an active PIE or game World");
				return false;
			}

			// 由本機玩家 0 沿既有 Opponent 關係找 CPU，再確認反向參照；不依距離或場景搜尋猜測對手。
			OutPlayer = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
			if (!IsValid(OutPlayer))
			{
				OutFailureReason = TEXT("player 0 is not a valid AFightingPlayerCharacter");
				return false;
			}

			OutCpu = Cast<AFightingCpuCharacter>(OutPlayer->GetOpponent());
			if (!IsValid(OutCpu))
			{
				OutFailureReason = TEXT("the player has no valid AFightingCpuCharacter opponent");
				return false;
			}

			if (OutCpu->GetOpponent() != OutPlayer)
			{
				OutFailureReason = TEXT("the player and CPU are not a reciprocal pair");
				return false;
			}

			if (!IsValid(OutPlayer->GetCapsuleComponent()) || !IsValid(OutCpu->GetCapsuleComponent()))
			{
				OutFailureReason = TEXT("the paired fighters do not have valid Capsule Components");
				return false;
			}

			return true;
		}

		/** 驗證 `on|1|off|0` 參數與當前配對後，派送至對應的碰撞切換流程。 */
		void Execute(const TArray<FString>& Args, UWorld* World)
		{
			const bool bEnable = Args.Num() == 1
				&& (Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase) || Args[0] == TEXT("1"));
			const bool bDisable = Args.Num() == 1
				&& (Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase) || Args[0] == TEXT("0"));
			if (!bEnable && !bDisable)
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.FighterOverlap on|1|off|0"));
				return;
			}

			AFightingPlayerCharacter* Player = nullptr;
			AFightingCpuCharacter* Cpu = nullptr;
			FString FailureReason;
			if (!TryGetFighterPair(World, Player, Cpu, FailureReason))
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.FighterOverlap failed: %s."), *FailureReason);
				return;
			}

			if (bEnable)
			{
				EnableOverlap(*World, *Player, *Cpu);
			}
			else
			{
				DisableOverlap(*World, *Player, *Cpu);
			}
		}

		/** 保存本次 World 的原始 Pawn 回應後，允許指定配對互相重疊。 */
		void EnableOverlap(UWorld& World, AFightingPlayerCharacter& Player, AFightingCpuCharacter& Cpu)
		{
			// 1. 以 World 分開保存狀態，避免同時開啟多個 PIE 世界時互相覆蓋碰撞備份。
			const TWeakObjectPtr<UWorld> WorldKey(&World);
			UCapsuleComponent* PlayerCapsule = Player.GetCapsuleComponent();
			UCapsuleComponent* CpuCapsule = Cpu.GetCapsuleComponent();
			if (FFighterOverlapState* ExistingState = States.Find(WorldKey))
			{
				if (ExistingState->Player == &Player
					&& ExistingState->Cpu == &Cpu
					&& ExistingState->PlayerCapsule.IsValid()
					&& ExistingState->CpuCapsule.IsValid())
				{
					// 重複 on 只重新套用 Overlap，不把目前的 Overlap 當成「原始值」覆蓋第一次備份。
					PlayerCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
					CpuCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
					UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.FighterOverlap is already on for %s and %s."),
						*Player.GetName(), *Cpu.GetName());
					return;
				}

				States.Remove(WorldKey);
			}

			// 2. 舊配對不再有效時丟棄舊備份，為目前角色保存精確回應；還原時不能一律假設原值是 Block。
			FFighterOverlapState& NewState = States.Add(WorldKey);
			NewState.Player = &Player;
			NewState.Cpu = &Cpu;
			NewState.PlayerCapsule = PlayerCapsule;
			NewState.CpuCapsule = CpuCapsule;
			NewState.PlayerPawnResponse = PlayerCapsule->GetCollisionResponseToChannel(ECC_Pawn);
			NewState.CpuPawnResponse = CpuCapsule->GetCollisionResponseToChannel(ECC_Pawn);

			// 3. 只改 Pawn Channel；牆面等 WorldStatic 的阻擋仍由原本碰撞設定負責。
			PlayerCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
			CpuCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
			UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.FighterOverlap on: %s and %s now overlap on Pawn; original responses saved."),
				*Player.GetName(), *Cpu.GetName());
		}

		/** 僅在膠囊已分離時還原原始 Pawn 回應，避免切回 Block 造成穿透修正。 */
		void DisableOverlap(UWorld& World, AFightingPlayerCharacter& Player, AFightingCpuCharacter& Cpu)
		{
			// 1. 必須有同一 World 的保存狀態，才能知道要還原什麼；沒有備份的 off 保持不動。
			const TWeakObjectPtr<UWorld> WorldKey(&World);
			FFighterOverlapState* ExistingState = States.Find(WorldKey);
			if (ExistingState == nullptr)
			{
				UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.FighterOverlap is already off; no saved collision state exists."));
				return;
			}

			// 2. 核對目前配對與保存物件是否仍有效，禁止把上一組角色的碰撞回應套到新對局。
			UCapsuleComponent* PlayerCapsule = ExistingState->PlayerCapsule.Get();
			UCapsuleComponent* CpuCapsule = ExistingState->CpuCapsule.Get();
			if (ExistingState->Player != &Player
				|| ExistingState->Cpu != &Cpu
				|| !IsValid(PlayerCapsule)
				|| !IsValid(CpuCapsule))
			{
				States.Remove(WorldKey);
				UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.FighterOverlap off failed: the saved fighter pair is no longer valid; state was cleared."));
				return;
			}

			// 3. 仍穿入時保留備份並拒絕還原，讓操作者分離後可以再次 off；直接恢復 Block 會觸發穿透修正。
			if (AreCapsulesOverlapping(*PlayerCapsule, *CpuCapsule))
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.FighterOverlap off refused: %s and %s capsules still overlap; separate them first."),
					*Player.GetName(), *Cpu.GetName());
				return;
			}

			// 4. 雙方都能安全還原後才移除備份，下一次 on 才會重新記錄當時的原始狀態。
			PlayerCapsule->SetCollisionResponseToChannel(ECC_Pawn, ExistingState->PlayerPawnResponse);
			CpuCapsule->SetCollisionResponseToChannel(ECC_Pawn, ExistingState->CpuPawnResponse);
			States.Remove(WorldKey);
			UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.FighterOverlap off: restored the saved Pawn responses for %s and %s."),
				*Player.GetName(), *Cpu.GetName());
		}

		/** World 銷毀時清除其弱參照與保存值，避免下一次 PIE 沿用舊狀態。 */
		void HandleWorldCleanup(UWorld* World, bool, bool)
		{
			States.Remove(TWeakObjectPtr<UWorld>(World));
		}

		/** `tnda.Debug.FighterOverlap` 的全域註冊物件。 */
		FAutoConsoleCommandWithWorldAndArgs Command;

		/** 解除 WorldCleanup 回呼所需的 Delegate Handle。 */
		FDelegateHandle WorldCleanupHandle;

		/** 依遊戲 World 保存當次指令啟用前的配對與碰撞回應。 */
		TMap<TWeakObjectPtr<UWorld>, FFighterOverlapState> States;
	};

	/** 模組生命週期內唯一的換邊指令實例。 */
	FFighterOverlapConsoleCommand FighterOverlapConsoleCommand;
#endif
}

ECombatState AFightingCharacter::ResolveIdleState(ECombatState Current, EFightingDefenseSource Intent)
{
	// Defending 只是「帶防禦意圖的待機」：權限同 Neutral、不播動畫；攻擊、硬直與終態不因意圖改變。
	if (!IsCombatStateActionable(Current))
	{
		return Current;
	}
	return Intent != EFightingDefenseSource::None ? ECombatState::Defending : ECombatState::Neutral;
}

EFightingDefenseSource AFightingCharacter::EvaluateDefenseIntentAs(ECombatState AssumedState) const
{
	return EFightingDefenseSource::None;
}

FString AFightingCharacter::GetDefenseSourceName(EFightingDefenseSource Source)
{
	return StaticEnum<EFightingDefenseSource>()->GetNameStringByValue(static_cast<int64>(Source));
}

void AFightingCharacter::ReturnToIdle(const TCHAR* Reason)
{
	SetCombatState(ResolveIdleState(ECombatState::Neutral, EvaluateDefenseIntentAs(ECombatState::Neutral)), Reason);
}

ECombatState AFightingCharacter::ResolveVictoryState(ECombatState Self, bool bOpponentKnockedOut)
{
	if (!bOpponentKnockedOut || IsCombatStateEnded(Self) || Self == ECombatState::Attacking)
	{
		return Self;
	}
	return ECombatState::Victory;
}

/** 本回合已定案為平手（含挑戰關卡把出界改判的平手）時，任何一方都不進 Victory。 */
static bool IsSettledRoundDraw(const UWorld* World)
{
	const AFightingGameMode* Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
	if (!Mode) { return false; }
	const FFightingRoundResult Result = Mode->GetRoundResult();
	return Result.bValid && Result.bDraw;
}

void AFightingCharacter::ResolveMatchOutcome()
{
	// 一般平手雙方都已 KnockedOut，本來就不會進 Victory；挑戰關卡的出界平手只有一方倒地，需在此擋下勝利姿勢。
	if (IsSettledRoundDraw(GetWorld())) { return; }
	const AFightingCharacter* Other = GetOpponent();
	if (!IsValid(Other) || Other->GetCombatState() != ECombatState::KnockedOut || IsCombatStateEnded(CombatState))
	{
		return;
	}
	if (ResolveVictoryState(CombatState, true) == ECombatState::Victory)
	{
		EnterVictory(TEXT("OpponentKnockedOut"));
		return;
	}
	// 攻擊中：本招完整收尾才進 Victory；已預約的後續不再接上倒地的對手。
	ClearCommandBuffer(TEXT("OpponentKnockedOut"));
}

bool AFightingCharacter::ShouldRingOut(bool bStandingOnGround, bool bOnArenaFloor, ECombatState Self, ECombatState Opponent)
{
	// 只看「腳踩到哪裡」：空中已在牆外不算，勝負已定後也不再翻盤。
	return bStandingOnGround && !bOnArenaFloor && !IsCombatStateEnded(Self) && !IsCombatStateEnded(Opponent);
}

void AFightingCharacter::QueueRingOutIfOutsideArena()
{
	if (!IsRoundFight()) { return; }
	// 離地軌跡期間（含落下、落地分開前）由離地流程接管位置，站穩並分開完成才判定，避免分開前的暫時落點誤判。
	const AActor* FloorActor = IsAirborneArcActive() ? nullptr : GetStandingFloorActor();
	const bool bStandingOnGround = FloorActor != nullptr;
	const bool bOnArenaFloor = bStandingOnGround && FloorActor->ActorHasTag(TndaFighterActorTags::ArenaFloor);
	const AFightingCharacter* Other = GetOpponent();
	// 沒有對手就沒有對局（例如開場防呆中止、CPU 尚未生成），不產生勝負。
	if (!IsValid(Other) || !ShouldRingOut(bStandingOnGround, bOnArenaFloor, CombatState, Other->GetCombatState()))
	{
		return;
	}
	UE_LOG(LogTndaFighter, Log, TEXT("Ring out: actor=%s location=%s floor=%s"),
		*GetName(), *GetActorLocation().ToCompactString(), *GetNameSafe(FloorActor));
	QueueKnockedOut(EFightingKnockOutCause::RingOut);
}

void AFightingCharacter::BeginKnockedOut(EFightingKnockOutCause Cause)
{
	if (IsCombatStateEnded(CombatState))
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StunTimer);
	}
	const FAlphaBlend FallbackBlend(0.1f);
	const FAlphaBlend& EndBlendIn = IsValid(EndLostMontage) ? EndLostMontage->BlendIn : FallbackBlend;
	// 與 BeginStun 相同：原攻擊按結束動作的 Blend In 淡出、舊反應以自身 Blend Out 退場；先釋放播放再轉移，Log 才記真實來源。
	StopAttackMontage(EndBlendIn);
	StopReactionMontage(EndBlendIn);
	ClearCommandBuffer(TEXT("KnockedOut"));
	HaltActiveMotion();
	KnockOutCause = Cause;
	SetCombatState(ECombatState::KnockedOut, *StaticEnum<EFightingKnockOutCause>()->GetNameStringByValue(static_cast<int64>(Cause)));
	PlayEndMontage(EndLostMontage.Get(), TEXT("KnockedOut"));
}

void AFightingCharacter::EnterVictory(const TCHAR* Reason)
{
	if (IsCombatStateEnded(CombatState))
	{
		return;
	}
	// 勝方可能同幀被打進硬直（互擊）：清掉計時器與反應播放，避免到期回呼或 AM_Hitted 蓋過結束動作。
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StunTimer);
	}
	StopReactionMontage(FAlphaBlend(0.15f));
	ClearCommandBuffer(TEXT("Victory"));
	HaltActiveMotion();
	SetCombatState(ECombatState::Victory, Reason);
	PlayEndMontage(EndWinMontage.Get(), TEXT("Victory"));
}

void AFightingCharacter::PlayEndMontage(UAnimMontage* Montage, const TCHAR* Label)
{
	// 結束動作沿用反應播放槽：EndPlay 會停止它；資產關閉 Auto Blend Out，因此 instance 停在最後一幀不結束。
	if (StartReactionMontage(Montage, Label))
	{
		UE_LOG(LogTndaFighter, Log, TEXT("%s montage started: actor=%s montage=%s instance=%d auto_blend_out=%d"),
			Label, *GetName(), *GetNameSafe(Montage), ReactionInstanceId, Montage->bEnableAutoBlendOut ? 1 : 0);
	}
}

FString AFightingCharacter::GetFighterSummaryText() const
{
	const UFightingHealthComponent* HealthComponent = GetHealthComponent();
	// 招式名稱取 Command 表的 Title（如「輕擊」）；沒有目前招式時 ID 為 0、名稱為 None。
	// 保留既有 KO 欄位位置，回合資料新增於其後，既有欄位順序不受影響。
	const UWorld* World = GetWorld();
	const AFightingGameMode* Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
	return FString::Printf(TEXT("%s | State %s | HP %d/%d | Attack %d %s | Phase %s | Stun %.3f s | DefIntent %s | KO %s | %s"),
		*GetName(), *StaticEnum<ECombatState>()->GetNameStringByValue(static_cast<int64>(CombatState)),
		IsValid(HealthComponent) ? HealthComponent->CurrentHealth : 0, IsValid(HealthComponent) ? HealthComponent->MaxHealth : 0,
		CurrentAttack.Id, CurrentAttack.Title.IsEmpty() ? TEXT("None") : *CurrentAttack.Title,
		*StaticEnum<EFightingAttackPhase>()->GetNameStringByValue(static_cast<int64>(AttackPhase)),
		GetStunRemainingSeconds(), *GetDefenseSourceName(EvaluateDefenseIntent()),
		*StaticEnum<EFightingKnockOutCause>()->GetNameStringByValue(static_cast<int64>(KnockOutCause)),
		IsValid(Mode) ? *Mode->GetRoundDebugText() : TEXT("Round n/a | RoundState n/a | RoundWait n/a"));
}

void AFightingCharacter::UpdateDefendingState()
{
	const EFightingDefenseSource Intent = EvaluateDefenseIntent();
	const ECombatState Idle = ResolveIdleState(CombatState, Intent);
	if (Idle != CombatState)
	{
		SetCombatState(Idle, Idle == ECombatState::Defending ? TEXT("DefenseIntent") : TEXT("DefenseIntentCleared"));
	}
}

bool AFightingCharacter::CanTransitionCombatState(ECombatState From, ECombatState To)
{
	// 終態只允許停留在自身；回合 Reset 留給 Week 13，本週沒有任何流程能離開 KnockedOut／Victory。
	if (From == ECombatState::KnockedOut || From == ECombatState::Victory)
	{
		return From == To;
	}
	return true;
}

void AFightingCharacter::SetCombatState(ECombatState NewState, const TCHAR* Reason)
{
	if (NewState == CombatState)
	{
		return;
	}
	if (!CanTransitionCombatState(CombatState, NewState))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Combat state rejected: actor=%s from=%s to=%s reason=%s"),
			*GetName(), *UEnum::GetValueAsString(CombatState), *UEnum::GetValueAsString(NewState), Reason);
		return;
	}
	// 以 Log 等級記錄，讓教學不必開 Verbose 就能在 Output Log 看到每次狀態轉移。
	UE_LOG(LogTndaFighter, Log, TEXT("Combat state: actor=%s from=%s to=%s reason=%s"),
		*GetName(), *UEnum::GetValueAsString(CombatState), *UEnum::GetValueAsString(NewState), Reason);
	const ECombatState PreviousState = CombatState;
	CombatState = NewState;
	// 連段結束（combo-scaling-counter，Week 12 移植）：戰鬥狀態只在這裡寫入，恢復、防禦成功、擊倒統一在此判定。
	// 擊倒那一擊本身已在 TryApplyHit 計入擊數並記錄，延後到這裡進入 KnockedOut 時才歸零。
	if (ShouldEndCombo(PreviousState, NewState) && ReceivedComboHitCount > 0)
	{
		UE_LOG(LogTndaFighter, Log, TEXT("Combo end: target=%s hits=%d to=%s"),
			*GetName(), ReceivedComboHitCount, *UEnum::GetValueAsString(NewState));
		ReceivedComboHitCount = 0;
	}
}

FFightingCameraShotRequest AFightingCharacter::GetActiveCameraShotRequest() const
{
	if (!IsAttacking() || CurrentAttack.CameraShot == ECombatCameraShot::None)
	{
		return FFightingCameraShotRequest();
	}
	return { CurrentAttack.CameraShot, CurrentAttack.Id, CameraShotActivationSerial };
}

AFightingCharacter::AFightingCharacter()
{
	// 共同方向資料需隨角色位置更新；衍生類別可覆寫 Tick Group 以配合各自的移動時序。
	PrimaryActorTick.bCanEverTick = true;

	// 世界面向由本類別統一寫入，CharacterMovement 不得再依移動方向旋轉角色。
	GetCharacterMovement()->bOrientRotationToMovement = false;

	// 生命值與判定元件由共用基底建立，玩家與 CPU 對稱；正式尺寸與位移以各角色 Blueprint 保存值為準，這裡只給預設。
	Health = CreateDefaultSubobject<UFightingHealthComponent>(TEXT("Health"));
	// 判定元件附掛在 Mesh 對應骨骼並隨動畫揮動；bUpdateOverlapsOnAnimationFinalize 維持查詢與除錯形狀同步，
	// Gameplay 命中則由正式動畫軌跡重建，不以 Overlap 事件作為權威來源。骨骼名與 CSV token 共用同一份清單。
	// 元件名稱固定為 Hitbox_<骨骼>／Hurtbox_<骨骼>，兩份角色 Blueprint 的 Components 樹以此辨識。
	for (const FName& Bone : TndaCommandData::HitboxNames())
	{
		USphereComponent* Hitbox = CreateDefaultSubobject<USphereComponent>(*FString::Printf(TEXT("Hitbox_%s"), *Bone.ToString()));
		Hitbox->SetupAttachment(GetMesh(), Bone);
		Hitbox->InitSphereRadius(12.0f);
		// Hitbox Profile 本身就是 NoCollision（靜止狀態），Active 階段才切成 QueryOnly；不在建構子呼叫 SetCollisionEnabled，
		// 因為引擎會因此把 Profile 標成 Custom，Blueprint 就看不到 Profile 名稱，日後修改 ini 也不會傳遞。
		Hitbox->SetCollisionProfileName(TEXT("Hitbox"));
		Hitbox->SetGenerateOverlapEvents(true);
		Hitboxes.Add(Bone, Hitbox);
	}
	// Capsule 軸是元件 Z，而 Manny 骨骼沿自身 X 軸延伸；Pitch -90 讓膠囊 +Z 順著骨骼方向，
	// 再以 X 位移把膠囊中心推到骨骼中段。頭與骨盆較短、小腿較長。
	// PIE 量測：head／pelvis／calf_r 的 +X 指向遠離父骨骼，calf_l 因左側骨骼鏡像而指向大腿，位移取負值才落在小腿中段。
	const FRotator AlongBone(-90.0f, 0.0f, 0.0f);
	for (const FName& Bone : TndaCommandData::HurtboxNames())
	{
		UCapsuleComponent* Hurtbox = CreateDefaultSubobject<UCapsuleComponent>(*FString::Printf(TEXT("Hurtbox_%s"), *Bone.ToString()));
		Hurtbox->SetupAttachment(GetMesh(), Bone);
		Hurtbox->SetRelativeRotation(AlongBone);
		if (Bone == TEXT("head"))
		{
			Hurtbox->InitCapsuleSize(11.0f, 15.0f);
			Hurtbox->SetRelativeLocation(FVector(8.0f, 0.0f, 0.0f));
		}
		else if (Bone == TEXT("pelvis"))
		{
			Hurtbox->InitCapsuleSize(18.0f, 22.0f);
		}
		else
		{
			Hurtbox->InitCapsuleSize(9.0f, 22.0f);
			Hurtbox->SetRelativeLocation(FVector(Bone == TEXT("calf_l") ? -20.0f : 20.0f, 0.0f, 0.0f));
		}
		// Hurtbox 常駐 QueryOnly，只與 Hitbox 產生 Overlap；對 Pawn、WorldStatic、Camera 全部 Ignore，不影響既有推擠與攝影機。
		Hurtbox->SetCollisionProfileName(TEXT("Hurtbox"));
		Hurtbox->SetGenerateOverlapEvents(true);
		Hurtboxes.Add(Bone, Hurtbox);
	}
}

#if !UE_BUILD_SHIPPING
void AFightingCharacter::OverrideReactionMontagesForAcceptance(UAnimMontage* InDefenseMontage, UAnimMontage* InHitReactionMontage)
{
	// acceptance 僅在當前 Development 程序內覆寫角色 instance 的建構時參照，不儲存資產，也不提供一般指令入口。
	DefenseMontage = InDefenseMontage;
	HitReactionMontage = InHitReactionMontage;
}
#endif

void AFightingCharacter::BeginPlay()
{
	Super::BeginPlay();
	// 正式入口與直接 stage1 都在生成角色前準備必要 Montage；建構預設物件時不可把戰鬥素材帶入 entry。
	DefenseMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Def"));
	HitReactionMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Hitted"));
	EndLostMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_EndLost"));
	EndWinMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_EndWin"));
	// 引擎在 CharacterMovement 的 PerformMovement 中先抽取並轉換 Montage Root Motion，再用它求速度與旋轉；
	// 在此接入原生 post-convert hook，確保該次攻擊位移只進入移動流程一次，且不帶根骨旋轉與高度。
	GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.BindUObject(this, &AFightingCharacter::ConstrainAttackRootMotion);
	// Blueprint 可能改過元件的碰撞啟用狀態；進場統一回到規格的靜止狀態，SetCollisionEnabled 在值相同時不會動 Profile。
	// 元件的 Overlap 保留給查詢與除錯，Gameplay 命中只由雙方 Actor 更新後的連續軌跡流程結算。
	for (const auto& Pair : Hitboxes)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
	for (const auto& Pair : Hurtboxes)
	{
		if (IsValid(Pair.Value)) { Pair.Value->SetCollisionEnabled(ECollisionEnabled::QueryOnly); }
	}
	WorldPostActorTickHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &AFightingCharacter::HandleWorldPostActorTick);
	RootTransformUpdatedHandle = GetCapsuleComponent()->TransformUpdated.AddUObject(this, &AFightingCharacter::HandleRootTransformUpdated);
	CurrentCombatFrame = CaptureCombatFrame();
	PreviousCombatFrame = CurrentCombatFrame;
}

USphereComponent* AFightingCharacter::FindHitbox(FName BoneName) const
{
	// 名稱來自 Command 資料的 Hitbox 欄，已在讀表時限定為三者之一；這裡仍以 Find 安全處理未知名稱。
	const TObjectPtr<USphereComponent>* Found = Hitboxes.Find(BoneName);
	return Found ? Found->Get() : nullptr;
}

UCapsuleComponent* AFightingCharacter::FindHurtbox(FName BoneName) const
{
	const TObjectPtr<UCapsuleComponent>* Found = Hurtboxes.Find(BoneName);
	return Found ? Found->Get() : nullptr;
}

bool AFightingCharacter::TryGetHurtboxBone(const UPrimitiveComponent* Component, FName& OutBoneName) const
{
	// 以元件身分比對而非名稱字串，避免其他 Actor 上同名元件被誤認為本角色的 Hurtbox。
	OutBoneName = NAME_None;
	for (const auto& Pair : Hurtboxes)
	{
		if (Component != nullptr && Pair.Value == Component)
		{
			OutBoneName = Pair.Key;
			return true;
		}
	}
	return false;
}

void AFightingCharacter::BeginActiveHitbox(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	// RoundOver 的晚到 Notify 仍可能屬於本招，但已不具傷害資格。
	if (!IsRoundFight()) { return; }
	// 同幀單點通知先派送；舊 Begin 可能在交接後才到達。先核對身分，再看此刻素材位置，禁止補開過期傷害。
	if (!IsCurrentAttackNotify(Animation, EventReference)) { return; }
	UpdateAttack();
	if (!IsCurrentAttackNotify(Animation, EventReference) || AttackPhase != EFightingAttackPhase::Active
		|| AttackTiming.PhaseAt(GetAttackPosition()) != EFightingAttackPhase::Active)
	{
		UE_LOG(LogTndaFighter, Verbose, TEXT("Damage notify ignored: actor=%s animation=%s attacking=%d"), *GetName(), *GetNameSafe(Animation), IsAttacking());
		return;
	}
	// 2. 部位來自 Command 資料，讀表已限定為三者之一；找不到元件只可能是 Blueprint 移除了它，記 Warning 後不命中。
	USphereComponent* Hitbox = FindHitbox(CurrentAttack.Hitbox);
	if (!IsValid(Hitbox))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Damage notify has no hitbox component: actor=%s command=%d hitbox=%s"), *GetName(), CurrentAttack.Id, *CurrentAttack.Hitbox.ToString());
		return;
	}
	// 3. 本週每份 Montage 只有一段 Notify；若已有另一顆開啟，先關閉再切換，任何時刻最多一顆 Active。
	if (ActiveHitbox == Hitbox) { return; }
	if (ActiveHitbox != nullptr && ActiveHitbox != Hitbox)
	{
		DeactivateHitbox();
	}
	ActiveHitbox = Hitbox;
	// QueryOnly 只維持 Active 形狀的查詢與除錯顯示；貼身零位移命中由連續幾何的退化線段處理。
	Hitbox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	if (bEnableCombatFeedback)
	{
		if (IsValid(FeedbackSettings)) { ReceiveAttackTrail(CurrentAttack.Montage, AttackInstanceId); }
		else if (!MissingFeedbackWarnings.Contains(TEXT("TrailSettings")))
		{
			MissingFeedbackWarnings.Add(TEXT("TrailSettings"));
			UE_LOG(LogTndaFighter, Warning, TEXT("CombatFeedback missing asset: attacker=%s asset=TrailSettings"), *GetName());
		}
	}
	UE_LOG(LogTndaFighter, Verbose, TEXT("Hitbox active: actor=%s command=%d hitbox=%s"), *GetName(), CurrentAttack.Id, *CurrentAttack.Hitbox.ToString());
}

void AFightingCharacter::EndActiveHitbox(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	// UpdateAttack 可能完成交接；重新核對來源後才可關閉本次 Hitbox。
	if (!IsCurrentAttackNotify(Animation, EventReference)) { return; }
	UpdateAttack();
	// 直接比 DamageEnd（含容差）而非 PhaseAt：時間資料無效時 PhaseAt 回 Startup，會讓 Hitbox 關不掉。
	if (!IsCurrentAttackNotify(Animation, EventReference) || FFightingAttackTiming::Reached(GetAttackPosition()) < AttackTiming.DamageEnd)
	{
		return;
	}
	DeactivateHitbox(true);
}

void AFightingCharacter::DeactivateHitbox(bool bAllowTrailFade)
{
	StopAttackTrail(!bAllowTrailFade);
	// 關閉後不再顯示／查詢 Active 元件；Gameplay 去重集合仍由 FinishAttack 清除，Notify 結束不清。
	if (IsValid(ActiveHitbox))
	{
		ActiveHitbox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		UE_LOG(LogTndaFighter, Verbose, TEXT("Hitbox inactive: actor=%s hitbox=%s"), *GetName(), *ActiveHitbox->GetName());
	}
	ActiveHitbox = nullptr;
}

void AFightingCharacter::PlayAttackTrail(UAnimMontage* Montage, int32 MontageInstanceId, UNiagaraSystem* System)
{
	// Blueprint 事件必須仍屬於這次播放；交接後同 Montage 的舊回呼不可在新招拉出 Ribbon。
	if (!bEnableCombatFeedback || !IsValid(ActiveHitbox) || Montage != CurrentAttack.Montage
		|| MontageInstanceId == INDEX_NONE || MontageInstanceId != AttackInstanceId || ActiveAttackTrail.IsValid()) { return; }
	if (!IsValid(System))
	{
		const FName WarningKey(*FString::Printf(TEXT("TrailEffect:%s"), *GetNameSafe(Montage)));
		if (!MissingFeedbackWarnings.Contains(WarningKey))
		{
			MissingFeedbackWarnings.Add(WarningKey);
			UE_LOG(LogTndaFighter, Warning, TEXT("CombatFeedback missing asset: attacker=%s asset=TrailEffect attack=%s settings=%s"),
				*GetName(), *GetNameSafe(Montage), *GetPathNameSafe(FeedbackSettings));
		}
		return;
	}
	// 每次 Active 都建立獨立元件；粒子需記錄骨骼移動的世界位置，舊招不能接到新位置。
	// Ribbon 的第一批粒子可能在下一次 FX Tick 才出現；Active 中先禁止零粒子自動銷毀。
	UNiagaraComponent* Trail = UNiagaraFunctionLibrary::SpawnSystemAttached(System, ActiveHitbox, NAME_None,
		FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget,
		false, false, ENCPoolMethod::None, false);
	if (!IsValid(Trail)) { return; }
	Trail->SetWorldScale3D(FVector(IsValid(FeedbackSettings) ? FeedbackSettings->TrailScale : 1.0f));
	Trail->Activate(true);
	ActiveAttackTrail = Trail;
	AttackTrailEffects.RemoveAll([](const TWeakObjectPtr<UNiagaraComponent>& Effect) { return !Effect.IsValid(); });
	AttackTrailEffects.Add(Trail);
	UE_LOG(LogTndaFighter, Log, TEXT("AttackTrailStarted: actor=%s attack=%s hitbox=%s sequence=%llu asset=%s active=%d"),
		*GetName(), *GetNameSafe(Montage), *ActiveHitbox->GetName(), AttackSequenceSerial,
		*System->GetName(), Trail->IsActive());
}

void AFightingCharacter::StopAttackTrail(bool bImmediate)
{
	if (UNiagaraComponent* Trail = ActiveAttackTrail.Get())
	{
		Trail->SetAutoDestroy(true);
		if (bImmediate) { Trail->DeactivateImmediate(); }
		else { Trail->Deactivate(); }
		UE_LOG(LogTndaFighter, Log, TEXT("AttackTrailStopped: actor=%s immediate=%d"), *GetName(), bImmediate);
	}
	ActiveAttackTrail.Reset();
}

void AFightingCharacter::ClearAttackTrails()
{
	StopAttackTrail(true);
	for (const TWeakObjectPtr<UNiagaraComponent>& Trail : AttackTrailEffects)
	{
		if (Trail.IsValid())
		{
			Trail->SetAutoDestroy(true);
			Trail->DeactivateImmediate();
		}
	}
	AttackTrailEffects.Reset();
}

AFightingCharacter::EHitRule AFightingCharacter::EvaluateHitRule(bool bActive, bool bIsOpponent, bool bTargetEnded, const TArray<FName>& AllowedHurtboxes, FName HurtboxBone, bool bAlreadyHit)
{
	// 依規格順序回報第一個不成立的原因；終態與清單外接觸都排在命中集合之前，因此不會消耗本次攻擊的命中。
	if (!bActive)
	{
		return EHitRule::Inactive;
	}
	if (!bIsOpponent)
	{
		return EHitRule::NotOpponent;
	}
	if (bTargetEnded)
	{
		return EHitRule::TargetEnded;
	}
	if (HurtboxBone.IsNone() || !AllowedHurtboxes.Contains(HurtboxBone))
	{
		return EHitRule::HurtboxNotAllowed;
	}
	if (bAlreadyHit)
	{
		return EHitRule::AlreadyHit;
	}
	return EHitRule::Hit;
}

AFightingCharacter::EHitOutcome AFightingCharacter::EvaluateHitOutcome(bool bDefenseHit, int32 HitstunFrames, int32 HealthAfter)
{
	// 防禦是在 Health 套用之前結算的結果；它優先於任何硬直資料或 HP 狀態，避免資料異常破壞格擋語意。
	if (bDefenseHit)
	{
		return EHitOutcome::Guard;
	}
	// 歸零的那一擊優先於硬直：擊倒不播挨打動作、不進 Hitstun。
	if (HealthAfter <= 0)
	{
		return EHitOutcome::KnockedOut;
	}
	return HitstunFrames > 0 ? EHitOutcome::Hitstun : EHitOutcome::DamageOnly;
}

float AFightingCharacter::ConvertDesignFramesToSeconds(int32 Frames)
{
	return static_cast<float>(FMath::Max(Frames, 0)) / DesignFramesPerSecond;
}

int32 AFightingCharacter::SecondsToDesignFrames(float Seconds)
{
	return FMath::RoundToInt(FMath::Max(Seconds, 0.0f) * DesignFramesPerSecond);
}

EFightingHitClassification AFightingCharacter::ClassifyHit(bool bTargetAttacking, EFightingAttackPhase TargetPhase, bool bHitterRecoveredFromTargetAttack)
{
	// 待機、防禦與硬直中都不是「出招途中被打」；連段第二擊起受擊方已在 Hitstun，因此只有第一擊帶分類。
	if (!bTargetAttacking)
	{
		return EFightingHitClassification::None;
	}
	switch (TargetPhase)
	{
	case EFightingAttackPhase::Startup:
	case EFightingAttackPhase::Active:
		// 同樣打在出招途中：進攻方搶先為破招，剛防住或挨完對方攻擊的防禦方反打為截擊。
		return bHitterRecoveredFromTargetAttack ? EFightingHitClassification::Interrupt : EFightingHitClassification::CounterHit;
	case EFightingAttackPhase::Link:
	case EFightingAttackPhase::Recovery:
		return EFightingHitClassification::Punish;
	default:
		return EFightingHitClassification::None;
	}
}

int32 AFightingCharacter::ResolveComboHitCount(bool bTargetInHitstun, int32 PreviousComboHitCount)
{
	// 上一擊的 Hitstun 尚未到期才算「連續被命中」；Neutral、Defending、Blockstun、Attacking 中被打都是新連段的第一擊。
	return bTargetInHitstun && PreviousComboHitCount > 0 ? PreviousComboHitCount + 1 : 1;
}

bool AFightingCharacter::ShouldEndCombo(ECombatState FromState, ECombatState ToState)
{
	// Hitstun → Hitstun 由 SetCombatState 的同狀態早退擋掉，不會走到這裡；其餘離開 Hitstun 的轉移都代表連段結束。
	return FromState == ECombatState::Hitstun && ToState != ECombatState::Hitstun;
}

float AFightingCharacter::ResolveComboScale(int32 ComboHit, float Step, float Floor)
{
	// 第一擊（或不在連段中）一律全額，不受 Floor 影響；即使企劃把 Floor 設成大於 1 也不會放大第一擊。
	if (ComboHit <= 1)
	{
		return 1.0f;
	}
	// Project Settings 有 Clamp，但 ini 可被手改；這裡再夾一次，保證倍率只會在 [0, 1] 之間遞減。
	const float SafeStep = FMath::Clamp(Step, 0.0f, 1.0f);
	const float SafeFloor = FMath::Clamp(Floor, 0.0f, 1.0f);
	return FMath::Clamp(1.0f - SafeStep * static_cast<float>(ComboHit - 1), SafeFloor, 1.0f);
}

int32 AFightingCharacter::ResolveScaledDamage(int32 RawDamage, float Multiplier, EFightingDamageRounding Rounding)
{
	// Damage 表填 0 是「命中但不扣血」的設計意圖，不能被「至少扣 1」改寫；負值由 Reader 擋下，這裡保守視為 0。
	if (RawDamage <= 0)
	{
		return 0;
	}
	const float Scaled = static_cast<float>(RawDamage) * FMath::Max(Multiplier, 0.0f);
	// 倍率多半是 0.1 的倍數，float 無法精確表示；容差讓 18.0000005 不會被 Ceil 進位成 19、17.9999995 不會被 Floor 捨成 17。
	constexpr float RoundingTolerance = 1.0e-4f;
	int32 Result = 0;
	switch (Rounding)
	{
	case EFightingDamageRounding::Floor:
		Result = FMath::FloorToInt(Scaled + RoundingTolerance);
		break;
	case EFightingDamageRounding::Ceil:
		Result = FMath::CeilToInt(Scaled - RoundingTolerance);
		break;
	case EFightingDamageRounding::Round:
	default:
		Result = FMath::RoundToInt(Scaled);
		break;
	}
	// 作業規格：每擊至少扣 1，避免長連段後段變成完全無傷害。
	return FMath::Max(Result, 1);
}

float AFightingCharacter::ResolveCounterHitDamageMultiplier(EFightingHitClassification Classification, float CounterHitMultiplier)
{
	// 作業規格：只有破招有傷害加成；截擊與確反只顯示標籤、維持原結果。加成不允許小於 1，避免 ini 手改成「破招反而變弱」。
	return Classification == EFightingHitClassification::CounterHit ? FMath::Max(CounterHitMultiplier, 1.0f) : 1.0f;
}

int32 AFightingCharacter::ResolveHitstunFrames(int32 BaseHitstun, EFightingHitClassification Classification, int32 BonusFrames)
{
	// Hitstun 0 是資料表「只扣血不硬直」的設計意圖（EvaluateHitOutcome 的 DamageOnly），破招加成不改寫這個結果。
	if (BaseHitstun <= 0 || Classification != EFightingHitClassification::CounterHit)
	{
		return BaseHitstun;
	}
	return BaseHitstun + FMath::Max(BonusFrames, 0);
}

bool AFightingCharacter::ResolveFrameAdvantage(bool bAttackerActionable, bool bDefenderActionable, float AttackerRemainingSeconds, float DefenderRemainingSeconds, int32& OutFrames)
{
	OutFrames = 0;
	// 連段進行中雙方都未恢復，不定案；先恢復者恢復的那一刻就以對方實際剩餘時間定案，後恢復者之後被打斷仍有值。
	if (!bAttackerActionable && !bDefenderActionable)
	{
		return false;
	}
	if (bAttackerActionable && !bDefenderActionable)
	{
		OutFrames = SecondsToDesignFrames(DefenderRemainingSeconds);
	}
	else if (!bAttackerActionable)
	{
		OutFrames = -SecondsToDesignFrames(AttackerRemainingSeconds);
	}
	return true;
}

bool AFightingCharacter::IsActionableForFrameAdvantage() const
{
	return IsCombatStateActionable(CombatState);
}

float AFightingCharacter::GetAttackRemainingSeconds() const
{
	const FAnimMontageInstance* Instance = GetAttackInstance();
	if (!IsAttacking() || Instance == nullptr || !IsValid(CurrentAttack.Montage))
	{
		return 0.0f;
	}
	// 攻擊期間包含自動淡出：淡出時 instance 仍依原倍率推進到 Montage 結尾，所以剩餘時間就是尚未播放的長度除以倍率。
	const float Rate = FMath::Abs(Instance->GetPlayRate());
	return Rate > UE_KINDA_SMALL_NUMBER ? FMath::Max(CurrentAttack.Montage->GetPlayLength() - Instance->GetPosition(), 0.0f) / Rate : 0.0f;
}

EFightingHitClassification AFightingCharacter::RecordExchangeHit(AFightingCharacter* Target, bool bGuard)
{
	if (!IsValid(Target))
	{
		return EFightingHitClassification::None;
	}
	// 分類在套用硬直前計算：此刻受擊方仍是命中當下的攻擊階段。對方最近一次以攻擊方身分打到的是本角色，代表本角色剛從它的攻擊恢復。
	const EFightingHitClassification Classification = ClassifyHit(Target->IsAttacking(), Target->AttackPhase, Target->RecentExchangeDefender.Get() == this);
	if (Classification != EFightingHitClassification::None)
	{
		Target->LastReceivedHitClassification = Classification;
		Target->LastReceivedHitClassificationTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : -1.0;
		UE_LOG(LogTndaFighter, Log, TEXT("HitClassification: attacker=%s target=%s class=%s target_command=%d target_phase=%s"),
			*GetName(), *Target->GetName(), *StaticEnum<EFightingHitClassification>()->GetNameStringByValue(static_cast<int64>(Classification)),
			Target->CurrentAttack.Id, *StaticEnum<EFightingAttackPhase>()->GetNameStringByValue(static_cast<int64>(Target->AttackPhase)));
	}
	// 受擊方自己進行中的交換被打斷，不產生幀優勢；它對本角色的反打紀錄也隨之失效。
	Target->ExchangeDefender.Reset();
	Target->RecentExchangeDefender.Reset();
	ExchangeDefender = Target;
	bExchangeLastGuard = bGuard;
	ExchangeLastCommandId = CurrentAttack.Id;
	RecentExchangeDefender = Target;
	// combo-scaling-counter：回傳本次分類，供 TryApplyHit 決定破招加成。
	return Classification;
}

void AFightingCharacter::UpdateFrameAdvantage()
{
	AFightingCharacter* Defender = ExchangeDefender.Get();
	if (Defender == nullptr)
	{
		return;
	}
	// 對手換人或任一方進入終態時，交換不會再有「恢復」可比較，直接放棄而不產生結果。
	if (Defender != GetOpponent() || IsCombatStateEnded(CombatState) || IsCombatStateEnded(Defender->GetCombatState()))
	{
		ExchangeDefender.Reset();
		return;
	}
	int32 Frames = 0;
	if (!ResolveFrameAdvantage(IsActionableForFrameAdvantage(), Defender->IsActionableForFrameAdvantage(),
		GetAttackRemainingSeconds(), Defender->GetStunRemainingSeconds(), Frames))
	{
		return;
	}
	ExchangeDefender.Reset();
	const double Now = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : -1.0;
	LastFrameAdvantage.bValid = true;
	LastFrameAdvantage.Frames = Frames;
	LastFrameAdvantage.bOnBlock = bExchangeLastGuard;
	LastFrameAdvantage.bAttacker = true;
	LastFrameAdvantage.WorldTime = Now;
	Defender->LastFrameAdvantage.bValid = true;
	Defender->LastFrameAdvantage.Frames = -Frames;
	Defender->LastFrameAdvantage.bOnBlock = bExchangeLastGuard;
	Defender->LastFrameAdvantage.bAttacker = false;
	Defender->LastFrameAdvantage.WorldTime = Now;
	// 固定格式供自動化比對：attacker_frames 為攻擊方視角，defender_frames 為其相反數。
	UE_LOG(LogTndaFighter, Log, TEXT("FrameAdvantage: attacker=%s defender=%s attacker_frames=%+d defender_frames=%+d on=%s last_command=%d"),
		*GetName(), *Defender->GetName(), Frames, -Frames, bExchangeLastGuard ? TEXT("Block") : TEXT("Hit"), ExchangeLastCommandId);
}

float AFightingCharacter::GetStunRemainingSeconds() const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World) || !StunTimer.IsValid())
	{
		return 0.0f;
	}
	// 計時器已到期或已清除時 GetTimerRemaining 回傳負值；對外只呈現非負秒數。
	return FMath::Max(0.0f, World->GetTimerManager().GetTimerRemaining(StunTimer));
}

void AFightingCharacter::OnHitResolved(EFightingDefenseSource DefenseSource, int32 Deducted)
{
	LastResolvedDefenseSource = DefenseSource;
	LastResolvedReactionType = DefenseSource != EFightingDefenseSource::None
		? EFightingReactionType::Defense : EFightingReactionType::Hit;
}

void AFightingCharacter::PrepareContinuousHitDetection(float InitialMontagePosition)
{
	// 每次播放都重建本招的形狀與姿勢快照，避免沿用前一個 instance 或 Reimport 前的資料。
#if !UE_BUILD_SHIPPING
	const bool bLogStats = CVarContinuousHitStats.GetValueOnGameThread() != 0;
	const uint64 PreparationStartedCycles = bLogStats ? FPlatformTime::Cycles64() : 0;
#endif
	ResetContinuousHitDetection();
	// 用這次 Montage 的實際起點建立增量基準；後續只補查播放過的進度，不用幀時間猜測動畫位置。
	LastProcessedMontagePosition = InitialMontagePosition;
	LastProcessedWorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : 0.0f;
	LastObservedMontagePlayRate = CurrentAttack.PlayRate;
	// 無傷害招式（例如越頂）本來就沒有 Hitbox 與 Active，不是資料錯誤，不記 Warning；
	// 本角色被打時，對手改以逐幀實測的 Hurtbox 內插，不需要這裡的姿勢快照。
	if (CurrentAttack.bNoDamage)
	{
		bContinuousHitDetectionSuppressed = true;
		return;
	}

	USphereComponent* Hitbox = FindHitbox(CurrentAttack.Hitbox);
	UAnimMontage* Montage = CurrentAttack.Montage;
	// 姿勢重建只支援附在本角色 Mesh 的球，以及單一 Slot／片段的 Montage；來源不明時不能猜軌跡來扣血。
	if (!IsValid(Hitbox) || !IsValid(Montage) || Hitbox->GetAttachParent() != GetMesh()
		|| Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() != 1)
	{
		bContinuousHitDetectionSuppressed = true;
		UE_LOG(LogTndaFighter, Warning,
			TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s reason=unsupported hitbox or animation source"),
			*GetName(), CurrentAttack.Id, *GetNameSafe(Montage));
		return;
	}

	// 保存實際元件的骨骼、相對位姿與原始半徑；世界縮放留到逐幀取樣時才套用。
	AttackHitboxBone = Hitbox->GetAttachSocketName();
	AttackHitboxRelativeTransform = Hitbox->GetRelativeTransform();
	AttackHitboxUnscaledRadius = Hitbox->GetUnscaledSphereRadius();
	AttackSkeletalMesh = GetMesh()->GetSkeletalMeshAsset();
	const TConstArrayView<FName> HurtboxNames = TndaCommandData::HurtboxNames();
	// 本角色出招時仍可能被對手打中；四個 Hurtbox 都要快照，才能重建同一時刻的受擊姿勢。
	// 陣列索引固定對應 HurtboxNames，不只保存本招允許攻擊的部位。
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(AttackHurtboxShapes); ++Index)
	{
		UCapsuleComponent* Hurtbox = Index < HurtboxNames.Num() ? FindHurtbox(HurtboxNames[Index]) : nullptr;
		if (!IsValid(Hurtbox) || Hurtbox->GetAttachParent() != GetMesh())
		{
			bContinuousHitDetectionSuppressed = true;
			UE_LOG(LogTndaFighter, Warning,
				TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s reason=missing hurtbox shape"),
				*GetName(), CurrentAttack.Id, *GetNameSafe(Montage));
			return;
		}
		FAttackCapsuleShape& Shape = AttackHurtboxShapes[Index];
		Shape.Component = Hurtbox;
		Shape.Bone = Hurtbox->GetAttachSocketName();
		Shape.RelativeTransform = Hurtbox->GetRelativeTransform();
		Shape.UnscaledRadius = Hurtbox->GetUnscaledCapsuleRadius();
		Shape.UnscaledHalfHeight = Hurtbox->GetUnscaledCapsuleHalfHeight();
	}
	// Active 範圍取自 Montage 資料，不等 NotifyBegin 才開始記錄；長幀可能一次跨完整段 Notify。
	for (const FAnimNotifyEvent& Notify : Montage->Notifies)
	{
		if (IsValid(Notify.NotifyStateClass) && Notify.NotifyStateClass->IsA<UFightingDamageNotifyState>())
		{
			// 時間必須落在本次 Montage 內；零長度 Notify 不應形成可命中的區間。
			// 與 PhaseAt 相同的邊界容差：區間整體提前容差，落在 k/60 的起點在第 k 幀就能接觸。
			const float Start = FMath::Clamp(Notify.GetTriggerTime() - FFightingAttackTiming::BoundaryTolerance, 0.0f, Montage->GetPlayLength());
			const float End = FMath::Clamp(Notify.GetEndTriggerTime() - FFightingAttackTiming::BoundaryTolerance, Start, Montage->GetPlayLength());
			if (End > Start)
			{
				AttackActiveRanges.Add({ Start, End });
			}
		}
	}
	// 缺少形狀、Active 或 Mesh 時，動畫照常播放，但不能用部分準備結果產生傷害。
	if (AttackHitboxBone.IsNone() || AttackHitboxUnscaledRadius <= 0.0 || AttackActiveRanges.IsEmpty()
		|| !AttackSkeletalMesh.IsValid())
	{
		bContinuousHitDetectionSuppressed = true;
		UE_LOG(LogTndaFighter, Warning,
			TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s reason=missing hitbox shape or Damage Notify"),
			*GetName(), CurrentAttack.Id, *GetNameSafe(Montage));
		return;
	}

	// Notify 在資產中的儲存順序未必是時間順序；先排序才能依最早接觸決定候選。
	AttackActiveRanges.Sort([](const FAttackActiveRange& A, const FAttackActiveRange& B)
	{
		return A.Start < B.Start;
	});
	// 快照覆蓋整段 Montage，因為對手可能在本角色的非 Active 時間攻擊本角色的 Hurtbox。
	// 配置樣本前先限制總分段數，避免超長資產讓出招當幀的姿勢重建成本失控。
	const int32 TotalPoseSegments = FMath::Max(1, FMath::CeilToInt(Montage->GetPlayLength() / ContinuousHitSampleInterval));
	if (TotalPoseSegments > MaxContinuousHitSegmentsPerUpdate)
	{
		bContinuousHitDetectionSuppressed = true;
		UE_LOG(LogTndaFighter, Warning,
			TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s preparation_segments=%d limit=%d"),
			*GetName(), CurrentAttack.Id, *GetNameSafe(Montage), TotalPoseSegments, MaxContinuousHitSegmentsPerUpdate);
		return;
	}

	AttackPoseSamples.Reserve(TotalPoseSegments + 1);
	// 尾點略早於播放長度，避免把 Montage 的結束邊界當成仍在播放的姿勢。
	const float End = Montage->GetPlayLength() - UE_KINDA_SMALL_NUMBER;
	// 先保存 Mesh 本地座標的動畫姿勢；逐幀再套用世界位姿，長幀才能補查中途的揮擊弧線。
	for (int32 Index = 0; Index <= TotalPoseSegments; ++Index)
	{
		const float Time = End * static_cast<float>(Index) / TotalPoseSegments;
		FAttackPoseSample Sample;
		Sample.MontageTime = Time;
		if (!ReconstructAttackPoseLocal(Time, Sample))
		{
			// 不留下可用一半的姿勢歷史；一處重建失敗就停用本招的連續判定。
			AttackPoseSamples.Reset();
			bContinuousHitDetectionSuppressed = true;
			UE_LOG(LogTndaFighter, Warning,
				TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s time=%g reason=pose preparation failed"),
				*GetName(), CurrentAttack.Id, *GetNameSafe(Montage), Time);
			return;
		}
		AttackPoseSamples.Add(MoveTemp(Sample));
	}
#if !UE_BUILD_SHIPPING
	if (bLogStats)
	{
		UE_LOG(LogTndaFighter, Display,
			TEXT("ContinuousHitStats prepare actor=%s command=%d pose_samples=%d prep_ms=%.3f"),
			*GetName(), CurrentAttack.Id, AttackPoseSamples.Num(),
			FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - PreparationStartedCycles));
	}
#endif
}

void AFightingCharacter::ResetContinuousHitDetection()
{
	// 新招準備也會呼叫此處；只清軌跡快照與判定門閂，操作鎖定及本招命中去重由 FinishAttack 管理。
	AttackActiveRanges.Reset();
	AttackPoseSamples.Reset();
	AttackSkeletalMesh.Reset();
	for (FAttackCapsuleShape& Shape : AttackHurtboxShapes)
	{
		Shape = FAttackCapsuleShape();
	}
	AttackHitboxBone = NAME_None;
	AttackHitboxRelativeTransform = FTransform::Identity;
	AttackHitboxUnscaledRadius = 0.0;
	LastProcessedMontagePosition = 0.0f;
	LastProcessedWorldTime = 0.0f;
	LastObservedMontagePlayRate = 1.0f;
	bContinuousHitDetectionSuppressed = false;
	bAttackDetectionClosed = false;
}

bool AFightingCharacter::ReconstructAttackPoseLocal(float MontagePosition, FAttackPoseSample& OutSample) const
{
	const UAnimMontage* Montage = CurrentAttack.Montage;
	const UAnimInstance* AnimInstance = AttackAnimInstance.Get();
	// 缺少本次播放的 Montage／AnimInstance 時，無法把指定進度對應到可信的骨骼姿勢。
	if (!IsValid(Montage) || !IsValid(AnimInstance) || Montage->SlotAnimTracks.Num() != 1)
	{
		return false;
	}

	// 從 Montage 的 Slot 軌道抽姿勢，讓片段起點與播放倍率由軌道換算，不直接把時間丟給來源 Sequence。
	const FAnimTrack* AnimationTrack = Montage->GetAnimationData(Montage->SlotAnimTracks[0].SlotName);
	// CompactPose 的骨骼集合來自這次播放者；稍後仍須把 MeshPose 骨骼索引映射成 CompactPose 索引。
	const FBoneContainer& RequiredBones = AnimInstance->GetRequiredBones();
	if (AnimationTrack == nullptr || !RequiredBones.IsValid())
	{
		return false;
	}
	// 出招準備可能由輸入回呼觸發，當下不一定有動畫更新原本提供的 MemStack 標記。
	FMemMark PoseMark(FMemStack::Get());
	// 軌道抽樣需要完整的 Pose／Curve／Attribute 容器；此處重建指定時間，不讀取畫面當前幀的骨骼快取。
	FCompactPose Pose;
	Pose.SetBoneContainer(&RequiredBones);
	FBlendedCurve Curve;
	Curve.InitFrom(RequiredBones);
	UE::Anim::FStackAttributeContainer Attributes;
	FAnimationPoseData PoseData(Pose, Curve, Attributes);
	// 正式 Montage 把來源根位移交給 CharacterMovement；重建局部姿勢時仍須抽離，
	// 否則 Y 左拳來源約 90 cm 的根位移會在 Mesh 世界位置上再加一次。
	AnimationTrack->GetAnimationPose(PoseData, FAnimExtractContext(MontagePosition, true));

	// 抽出的骨骼 Transform 相對各自父骨骼；先展開父鏈，附掛球／膠囊才能取得 Mesh 空間姿勢。
	FCSPose<FCompactPose> ComponentSpacePose;
	ComponentSpacePose.InitPose(Pose);
	const auto ReconstructAttachment = [&](FName Bone, const FTransform& RelativeTransform, FTransform& OutTransform)
	{
		// 必須能在本次 RequiredBones 找到骨骼及 CompactPose 映射；不能以單位矩陣或上一幀位置代替。
		const int32 MeshBoneIndex = RequiredBones.GetPoseBoneIndexForBoneName(Bone);
		if (MeshBoneIndex == INDEX_NONE)
		{
			return false;
		}
		const FCompactPoseBoneIndex CompactBoneIndex = RequiredBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBoneIndex));
		if (CompactBoneIndex.GetInt() == INDEX_NONE)
		{
			return false;
		}
		// 先套元件相對骨骼的位姿，再套骨骼的 Mesh 空間位姿；世界位姿留給逐幀判定時對齊雙方時間。
		OutTransform = RelativeTransform * ComponentSpacePose.GetComponentSpaceTransform(CompactBoneIndex);
		return !OutTransform.ContainsNaN();
	};
	// 攻擊球和全部受擊膠囊都取自同一份姿勢；本角色出招期間也可能成為對手的受擊目標。
	if (!ReconstructAttachment(AttackHitboxBone, AttackHitboxRelativeTransform, OutSample.HitboxComponentTransform))
	{
		return false;
	}
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(AttackHurtboxShapes); ++Index)
	{
		if (!ReconstructAttachment(AttackHurtboxShapes[Index].Bone, AttackHurtboxShapes[Index].RelativeTransform,
			OutSample.HurtboxComponentTransforms[Index]))
		{
			return false;
		}
	}
	// 只有全部附掛姿勢有效才交付樣本；任何失敗由呼叫端停用本招判定，不使用部分結果。
	return true;
}

bool AFightingCharacter::FindAttackPoseSpan(float MontagePosition, int32& OutLowerIndex, int32& OutUpperIndex, float& OutAlpha) const
{
	if (AttackPoseSamples.IsEmpty())
	{
		return false;
	}
	int32 UpperIndex = 0;
	int32 EndIndex = AttackPoseSamples.Num() - 1;
	while (UpperIndex < EndIndex)
	{
		const int32 MiddleIndex = (UpperIndex + EndIndex) / 2;
		if (AttackPoseSamples[MiddleIndex].MontageTime < MontagePosition)
		{
			UpperIndex = MiddleIndex + 1;
		}
		else
		{
			EndIndex = MiddleIndex;
		}
	}
	OutUpperIndex = UpperIndex;
	OutLowerIndex = UpperIndex > 0 ? UpperIndex - 1 : UpperIndex;
	OutAlpha = 0.0f;
	if (OutLowerIndex != OutUpperIndex
		&& AttackPoseSamples[OutLowerIndex].MontageTime < AttackPoseSamples[OutUpperIndex].MontageTime)
	{
		const FAttackPoseSample& Lower = AttackPoseSamples[OutLowerIndex];
		const FAttackPoseSample& Upper = AttackPoseSamples[OutUpperIndex];
		OutAlpha = FMath::Clamp((MontagePosition - Lower.MontageTime) / (Upper.MontageTime - Lower.MontageTime), 0.0f, 1.0f);
	}
	return true;
}

bool AFightingCharacter::SampleAttackHitbox(float MontagePosition, const FTransform& MeshTransform, FVector& OutCenter, double& OutRadius) const
{
	const USkeletalMeshComponent* MeshComponent = GetMesh();
	int32 LowerIndex = 0;
	int32 UpperIndex = 0;
	float Alpha = 0.0f;
	if (!IsValid(MeshComponent) || MeshComponent->GetSkeletalMeshAsset() != AttackSkeletalMesh.Get()
		|| !FindAttackPoseSpan(MontagePosition, LowerIndex, UpperIndex, Alpha))
	{
		return false;
	}
	FTransform LocalTransform;
	LocalTransform.Blend(AttackPoseSamples[LowerIndex].HitboxComponentTransform,
		AttackPoseSamples[UpperIndex].HitboxComponentTransform, Alpha);
	const FTransform HitboxWorldTransform = LocalTransform * MeshTransform;
	OutCenter = HitboxWorldTransform.GetLocation();
	OutRadius = AttackHitboxUnscaledRadius * HitboxWorldTransform.GetMinimumAxisScale();
	return OutRadius > 0.0 && !OutCenter.ContainsNaN();
}

bool AFightingCharacter::SampleAttackHurtbox(int32 HurtboxIndex, float MontagePosition,
	const FTransform& MeshTransform, FCombatCapsuleFrame& OutShape) const
{
	int32 LowerIndex = 0;
	int32 UpperIndex = 0;
	float Alpha = 0.0f;
	if (!IsValid(GetMesh()) || GetMesh()->GetSkeletalMeshAsset() != AttackSkeletalMesh.Get()
		|| HurtboxIndex < 0 || HurtboxIndex >= UE_ARRAY_COUNT(AttackHurtboxShapes)
		|| !FindAttackPoseSpan(MontagePosition, LowerIndex, UpperIndex, Alpha))
	{
		return false;
	}
	const FAttackCapsuleShape& Source = AttackHurtboxShapes[HurtboxIndex];
	if (!Source.Component.IsValid())
	{
		return false;
	}
	FTransform LocalTransform;
	LocalTransform.Blend(AttackPoseSamples[LowerIndex].HurtboxComponentTransforms[HurtboxIndex],
		AttackPoseSamples[UpperIndex].HurtboxComponentTransforms[HurtboxIndex], Alpha);
	const FTransform WorldTransform = LocalTransform * MeshTransform;
	const FVector Scale = WorldTransform.GetScale3D();
	OutShape.Component = Source.Component;
	OutShape.Transform = WorldTransform;
	OutShape.Radius = Source.UnscaledRadius * FMath::Min(Scale.X, Scale.Y);
	const double HalfHeight = Source.UnscaledHalfHeight * Scale.Z;
	OutShape.HalfSegment = FMath::Max(0.0, HalfHeight - OutShape.Radius);
	const FVector Offset = WorldTransform.GetRotation().GetAxisZ() * OutShape.HalfSegment;
	OutShape.Start = WorldTransform.GetLocation() - Offset;
	OutShape.End = WorldTransform.GetLocation() + Offset;
	return OutShape.Radius > 0.0 && !WorldTransform.ContainsNaN();
}

bool AFightingCharacter::SampleHurtboxAtWorldAlpha(int32 HurtboxIndex, UCapsuleComponent* Hurtbox,
	float WorldAlpha, FCombatCapsuleFrame& OutShape) const
{
	if (HurtboxIndex < 0 || HurtboxIndex >= UE_ARRAY_COUNT(CurrentCombatFrame.Hurtboxes)
		|| !CurrentCombatFrame.SkeletalMesh.IsValid()
		|| PreviousCombatFrame.SkeletalMesh != CurrentCombatFrame.SkeletalMesh
		|| CurrentCombatFrame.SkeletalMesh.Get() != (IsValid(GetMesh()) ? GetMesh()->GetSkeletalMeshAsset() : nullptr))
	{
		return false;
	}
	const FCombatCapsuleFrame& Before = PreviousCombatFrame.Hurtboxes[HurtboxIndex];
	const FCombatCapsuleFrame& After = CurrentCombatFrame.Hurtboxes[HurtboxIndex];
	if (Before.Component.Get() != Hurtbox || After.Component.Get() != Hurtbox)
	{
		return false;
	}
	const bool bSameAttack = CurrentCombatFrame.AttackInstanceId != INDEX_NONE
		&& PreviousCombatFrame.AttackInstanceId == CurrentCombatFrame.AttackInstanceId
		&& !AttackPoseSamples.IsEmpty();
	if (bSameAttack)
	{
		FTransform MeshTransform;
		MeshTransform.Blend(PreviousCombatFrame.MeshTransform, CurrentCombatFrame.MeshTransform, WorldAlpha);
		const float MontagePosition = FMath::Lerp(PreviousCombatFrame.MontagePosition,
			CurrentCombatFrame.MontagePosition, WorldAlpha);
		return SampleAttackHurtbox(HurtboxIndex, MontagePosition, MeshTransform, OutShape);
	}
	FCombatCapsuleFrame AttackStartShape;
	const FCombatCapsuleFrame* InterpolationEnd = &After;
	float InterpolationAlpha = WorldAlpha;
	if (CurrentCombatFrame.AttackInstanceId != INDEX_NONE && !AttackPoseSamples.IsEmpty())
	{
		UAnimInstance* AnimInstance = AttackAnimInstance.Get();
		const FAnimMontageInstance* Instance = IsValid(AnimInstance)
			? AnimInstance->GetMontageInstanceForID(CurrentCombatFrame.AttackInstanceId) : nullptr;
		const float PlayRate = Instance ? FMath::Abs(Instance->GetPlayRate()) : FMath::Abs(CurrentAttack.PlayRate);
		const float MeshRate = IsValid(GetMesh()) ? FMath::Abs(GetMesh()->GlobalAnimRateScale) : 1.0f;
		const float FrameDuration = FMath::Max(UE_SMALL_NUMBER,
			CurrentCombatFrame.WorldTime - PreviousCombatFrame.WorldTime);
		// World 時間只在 Tick 邊界更新；以首幀實際 Montage 進度與倍率估起點，不把待機姿勢當成整幀的攻擊姿勢。
		const float StartAlpha = FMath::Clamp(1.0f - CurrentCombatFrame.MontagePosition
			/ FMath::Max(UE_SMALL_NUMBER, FrameDuration * PlayRate * MeshRate), 0.0f, 1.0f);
		FTransform MeshTransform;
		MeshTransform.Blend(PreviousCombatFrame.MeshTransform, CurrentCombatFrame.MeshTransform, WorldAlpha);
		if (WorldAlpha >= StartAlpha && StartAlpha < 1.0f - UE_KINDA_SMALL_NUMBER)
		{
			const float MontageAlpha = (WorldAlpha - StartAlpha) / (1.0f - StartAlpha);
			return SampleAttackHurtbox(HurtboxIndex,
				CurrentCombatFrame.MontagePosition * MontageAlpha, MeshTransform, OutShape);
		}
		FTransform StartMeshTransform;
		StartMeshTransform.Blend(PreviousCombatFrame.MeshTransform,
			CurrentCombatFrame.MeshTransform, StartAlpha);
		if (!SampleAttackHurtbox(HurtboxIndex, 0.0f, StartMeshTransform, AttackStartShape))
		{
			return false;
		}
		InterpolationEnd = &AttackStartShape;
		InterpolationAlpha = StartAlpha > UE_KINDA_SMALL_NUMBER ? WorldAlpha / StartAlpha : 0.0f;
	}
	// 首幀起招點以前只在待機實測形狀與零秒攻擊形狀之間內插；無攻擊時使用兩個真實端點。
	OutShape.Component = Hurtbox;
	OutShape.Transform.Blend(Before.Transform, InterpolationEnd->Transform, InterpolationAlpha);
	OutShape.Radius = FMath::Max(Before.Radius, InterpolationEnd->Radius);
	OutShape.HalfSegment = FMath::Lerp(Before.HalfSegment, InterpolationEnd->HalfSegment, InterpolationAlpha);
	const FVector Offset = OutShape.Transform.GetRotation().GetAxisZ() * OutShape.HalfSegment;
	OutShape.Start = OutShape.Transform.GetLocation() - Offset;
	OutShape.End = OutShape.Transform.GetLocation() + Offset;
	return true;
}

TOptional<AFightingCharacter::FAttackHitCandidate> AFightingCharacter::EvaluateAttackInterval(float PreviousMontagePosition, float CurrentMontagePosition)
{
	struct FEvaluationRange
	{
		float Start = 0.0f;
		float End = 0.0f;
		int32 SegmentCount = 0;
	};

	TArray<FEvaluationRange, TInlineAllocator<2>> EvaluationRanges;
	int32 TotalSegmentCount = 0;
#if !UE_BUILD_SHIPPING
	const bool bLogStats = CVarContinuousHitStats.GetValueOnGameThread() != 0;
	const uint64 EvaluationStartedCycles = bLogStats ? FPlatformTime::Cycles64() : 0;
	int32 ProcessedSegmentCount = 0;
	int32 QueryCount = 0;
	ON_SCOPE_EXIT
	{
		if (bLogStats && (ProcessedSegmentCount > 0 || bContinuousHitDetectionSuppressed))
		{
			UE_LOG(LogTndaFighter, Display,
				TEXT("ContinuousHitStats update actor=%s command=%d delta=%.4f segments=%d processed=%d queries=%d detect_ms=%.3f"),
				*GetName(), CurrentAttack.Id, GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.0f,
				TotalSegmentCount, ProcessedSegmentCount, QueryCount,
				FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - EvaluationStartedCycles));
		}
	};
#endif
	for (const FAttackActiveRange& ActiveRange : AttackActiveRanges)
	{
		const float Start = FMath::Max(PreviousMontagePosition, ActiveRange.Start);
		if (Start >= ActiveRange.End)
		{
			continue;
		}
		float End = FMath::Min(CurrentMontagePosition, ActiveRange.End);
		if (End < Start)
		{
			continue;
		}
		// Active 結束不含；跨到 Recovery 時將最後樣本留在邊界內，避免把結束姿勢算成有效接觸。
		if (End >= ActiveRange.End)
		{
			End = ActiveRange.End - UE_KINDA_SMALL_NUMBER;
			if (End < Start)
			{
				continue;
			}
		}
		const int32 SegmentCount = FMath::Max(1, FMath::CeilToInt((End - Start) / ContinuousHitSampleInterval));
		TotalSegmentCount += SegmentCount;
		EvaluationRanges.Add({ Start, End, SegmentCount });
	}
	if (EvaluationRanges.IsEmpty())
	{
		return {};
	}
	int32 UpdateBudget = MaxContinuousHitSegmentsPerUpdate;
#if !UE_BUILD_SHIPPING
	UpdateBudget = FMath::Clamp(CVarContinuousHitUpdateBudget.GetValueOnGameThread(), 1, MaxContinuousHitSegmentsPerUpdate);
#endif
	if (TotalSegmentCount > UpdateBudget)
	{
		bContinuousHitDetectionSuppressed = true;
		UE_LOG(LogTndaFighter, Warning,
			TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s segments=%d limit=%d"),
			*GetName(), CurrentAttack.Id, *GetNameSafe(CurrentAttack.Montage), TotalSegmentCount, UpdateBudget);
		return {};
	}

	AFightingCharacter* Target = GetOpponent();
	if (!IsValid(Target) || Target == this || HitCharacters.Contains(TWeakObjectPtr<AFightingCharacter>(Target)))
	{
		return {};
	}

	for (const FEvaluationRange& Range : EvaluationRanges)
	{
		TArray<FVector, TInlineAllocator<MaxContinuousHitSegmentsPerUpdate + 1>> Centers;
		TArray<float, TInlineAllocator<MaxContinuousHitSegmentsPerUpdate + 1>> SampleTimes;
		TArray<float, TInlineAllocator<MaxContinuousHitSegmentsPerUpdate + 1>> WorldAlphas;
		TArray<double, TInlineAllocator<MaxContinuousHitSegmentsPerUpdate + 1>> Radii;
		Centers.Reserve(Range.SegmentCount + 1);
		SampleTimes.Reserve(Range.SegmentCount + 1);
		WorldAlphas.Reserve(Range.SegmentCount + 1);
		Radii.Reserve(Range.SegmentCount + 1);
		for (int32 SampleIndex = 0; SampleIndex <= Range.SegmentCount; ++SampleIndex)
		{
			const float Alpha = static_cast<float>(SampleIndex) / static_cast<float>(Range.SegmentCount);
			const float SampleTime = FMath::Lerp(Range.Start, Range.End, Alpha);
			const float WorldAlpha = FMath::Clamp(
				(SampleTime - PreviousMontagePosition) / (CurrentMontagePosition - PreviousMontagePosition), 0.0f, 1.0f);
			FTransform MeshTransform;
			MeshTransform.Blend(PreviousCombatFrame.MeshTransform, CurrentCombatFrame.MeshTransform, WorldAlpha);
			FVector Center;
			double SphereRadius = 0.0;
			if (!SampleAttackHitbox(SampleTime, MeshTransform, Center, SphereRadius))
			{
				bContinuousHitDetectionSuppressed = true;
				UE_LOG(LogTndaFighter, Warning,
					TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s time=%g reason=pose reconstruction failed"),
					*GetName(), CurrentAttack.Id, *GetNameSafe(CurrentAttack.Montage), SampleTime);
				return {};
			}
			Centers.Add(Center);
			SampleTimes.Add(SampleTime);
			WorldAlphas.Add(WorldAlpha);
			Radii.Add(SphereRadius);
		}

		// 先按時間段、再按 Command 部位順序處理；同段碰到多部位時由資料中的 Hurtboxes 順序決定顯示部位。
		for (int32 SegmentIndex = 0; SegmentIndex < Range.SegmentCount; ++SegmentIndex)
		{
#if !UE_BUILD_SHIPPING
			++ProcessedSegmentCount;
			bool bSegmentDrawn = false;
#endif
			const double SegmentSphereRadius = FMath::Max(Radii[SegmentIndex], Radii[SegmentIndex + 1]);
			UCapsuleComponent* FirstHurtbox = nullptr;
			FName FirstHurtboxBone = NAME_None;
			double FirstContactAlpha = TNumericLimits<double>::Max();
			FVector FirstContactLocation = FVector::ZeroVector;
			FVector FirstContactNormal = FVector::ForwardVector;
			for (const FName HurtboxBone : CurrentAttack.Hurtboxes)
			{
				UCapsuleComponent* Hurtbox = Target->FindHurtbox(HurtboxBone);
				if (!IsValid(Hurtbox))
				{
					continue;
				}
				const TConstArrayView<FName> Names = TndaCommandData::HurtboxNames();
				int32 HurtboxIndex = INDEX_NONE;
				for (int32 Index = 0; Index < Names.Num(); ++Index)
				{
					if (Names[Index] == HurtboxBone)
					{
						HurtboxIndex = Index;
						break;
					}
				}
				if (HurtboxIndex == INDEX_NONE || HurtboxIndex >= UE_ARRAY_COUNT(Target->CurrentCombatFrame.Hurtboxes))
				{
					continue;
				}
				const float StartAlpha = WorldAlphas[SegmentIndex];
				const float EndAlpha = WorldAlphas[SegmentIndex + 1];
				const auto ShapeAt = [&](float TimeAlpha, FCombatCapsuleFrame& OutShape)
				{
					return Target->SampleHurtboxAtWorldAlpha(HurtboxIndex, Hurtbox, TimeAlpha, OutShape);
				};
				FCombatCapsuleFrame StartShape;
				FCombatCapsuleFrame EndShape;
				if (!ShapeAt(StartAlpha, StartShape) || !ShapeAt(EndAlpha, EndShape))
				{
					continue;
				}
#if !UE_BUILD_SHIPPING
				++QueryCount;
				if (bCollectCombatTrace && !bSegmentDrawn)
				{
					CombatTraceSegments.Add(Centers[SegmentIndex]);
					CombatTraceSegments.Add(Centers[SegmentIndex + 1]);
					bSegmentDrawn = true;
				}
#endif
				double ContactAlpha = 0.0;
				if (TndaFighter::HitDetection::FindFirstMovingSphereCapsuleIntersection(
					Centers[SegmentIndex], Centers[SegmentIndex + 1],
					SegmentSphereRadius,
					StartShape.Start, StartShape.End, EndShape.Start, EndShape.End,
					FMath::Max(StartShape.Radius, EndShape.Radius),
					ContactAlpha)
					&& ContactAlpha < FirstContactAlpha - UE_DOUBLE_KINDA_SMALL_NUMBER)
				{
					// 嚴格更早才取代；同時接觸保留 Command Hurtboxes 原始順序作為穩定 tie-break。
					FirstHurtbox = Hurtbox;
					FirstHurtboxBone = HurtboxBone;
					FirstContactAlpha = ContactAlpha;
					const FVector SphereCenter = FMath::Lerp(Centers[SegmentIndex], Centers[SegmentIndex + 1], ContactAlpha);
					const FVector CapsuleStart = FMath::Lerp(StartShape.Start, EndShape.Start, ContactAlpha);
					const FVector CapsuleEnd = FMath::Lerp(StartShape.End, EndShape.End, ContactAlpha);
					const TndaFighter::HitDetection::FSphereCapsuleContact Contact = TndaFighter::HitDetection::ComputeSphereCapsuleContact(
						SphereCenter, Centers[SegmentIndex + 1] - Centers[SegmentIndex],
						CapsuleStart, CapsuleEnd, FMath::Lerp(StartShape.Radius, EndShape.Radius, ContactAlpha));
					FirstContactLocation = Contact.Location;
					FirstContactNormal = Contact.Normal;
				}
			}
			if (IsValid(FirstHurtbox))
			{
				const float ContactTime = FMath::Lerp(
					SampleTimes[SegmentIndex],
					SampleTimes[SegmentIndex + 1],
					FirstContactAlpha);
				const bool bCompensated = ContactTime < CurrentMontagePosition - UE_KINDA_SMALL_NUMBER;
				return FAttackHitCandidate{ Target, FirstHurtbox, FirstHurtboxBone, ContactTime, bCompensated,
					FirstContactLocation, FirstContactNormal };
			}
		}
	}
	return {};
}

void AFightingCharacter::PlayCombatFeedback(const FFightingCombatFeedback& Feedback, const FFightingFeedbackSelection& Selection)
{
	if (!bEnableCombatFeedback || Feedback.Attacker != this || !IsValid(GetWorld()))
	{
		return;
	}
	const AFightingGameMode* Mode = GetWorld()->GetAuthGameMode<AFightingGameMode>();
	// Blueprint 回呼可能晚於回合重設或原招收尾；只接受仍屬於當前 Fight 與攻擊序列的事件。
	if (!IsValid(Mode) || !Mode->IsRoundFight() || Feedback.Match != Mode->GetMatchState().Match
		|| Feedback.Round != Mode->GetRoundNumber()
		|| Feedback.AttackSequence != static_cast<int64>(GetAttackSequenceSerial()))
	{
		return;
	}
	if (!IsValid(FeedbackSettings))
	{
		if (!MissingFeedbackWarnings.Contains(TEXT("FeedbackSettings")))
		{
			MissingFeedbackWarnings.Add(TEXT("FeedbackSettings"));
			UE_LOG(LogTndaFighter, Warning, TEXT("CombatFeedback missing settings: attacker=%s"), *GetName());
		}
		return;
	}
	FeedbackAudioComponents.RemoveAll([](const TWeakObjectPtr<UAudioComponent>& Audio) { return !Audio.IsValid(); });
	FeedbackEffects.RemoveAll([](const TWeakObjectPtr<UNiagaraComponent>& Effect) { return !Effect.IsValid(); });
	int32 SpawnedSounds = 0;
	int32 SpawnedEffects = 0;
	auto WarnMissing = [this, &Feedback](FName Kind)
	{
		// Hit／Block 及不同 Montage 各自提示，讓共用資料資產的缺漏可直接定位。
		const FName Key(*FString::Printf(TEXT("%d:%s:%s"), static_cast<int32>(Feedback.Kind),
			*Kind.ToString(), *GetNameSafe(Feedback.AttackMontage)));
		if (!MissingFeedbackWarnings.Contains(Key))
		{
			MissingFeedbackWarnings.Add(Key);
			UE_LOG(LogTndaFighter, Warning, TEXT("CombatFeedback missing asset: attacker=%s asset=%s montage=%s settings=%s"),
				*GetName(), *Kind.ToString(), *GetNameSafe(Feedback.AttackMontage), *GetPathNameSafe(FeedbackSettings));
		}
	};
	auto SpawnActionSound = [this, &Feedback, &Selection, &SpawnedSounds](USoundBase* Sound, float Volume)
	{
		if (UAudioComponent* Audio = UGameplayStatics::SpawnSoundAtLocation(
			this, Sound, Feedback.Location, FRotator::ZeroRotator,
			Volume, Selection.Pitch, 0.0f, Selection.Attenuation))
		{
			FeedbackAudioComponents.Add(Audio);
			++SpawnedSounds;
		}
	};
	if (IsValid(Selection.AttackSound))
	{
		SpawnActionSound(Selection.AttackSound, Selection.AttackVolume);
	}
	else
	{
		WarnMissing(Feedback.Kind == EFightingContactFeedbackKind::Block ? TEXT("BlockSound") : TEXT("AttackSound"));
	}
	if (Feedback.Kind == EFightingContactFeedbackKind::Hit)
	{
		if (IsValid(Selection.HurtSound))
		{
			SpawnActionSound(Selection.HurtSound, Selection.HurtVolume);
		}
		else
		{
			WarnMissing(TEXT("HurtSound"));
		}
	}
	if (IsValid(Selection.HitEffect))
	{
		if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			GetWorld(), Selection.HitEffect, Feedback.Location + Feedback.Normal * Selection.EffectNormalOffset,
			Feedback.Normal.Rotation(), FVector(Selection.EffectScale)))
		{
			FeedbackEffects.Add(Effect);
			++SpawnedEffects;
		}
	}
	else
	{
		WarnMissing(Feedback.Kind == EFightingContactFeedbackKind::Block ? TEXT("BlockEffect") : TEXT("HitEffect"));
	}
	UE_LOG(LogTndaFighter, Log,
		TEXT("CombatFeedbackPlayed: attacker=%s kind=%d sequence=%lld attack=%s sounds=%d effects=%d location=%s"),
		*GetName(), static_cast<int32>(Feedback.Kind), Feedback.AttackSequence, *GetNameSafe(Feedback.AttackMontage),
		SpawnedSounds, SpawnedEffects, *Feedback.Location.ToCompactString());
}

void AFightingCharacter::ClearCombatFeedback()
{
	ClearAttackTrails();
	for (const TWeakObjectPtr<UAudioComponent>& Audio : FeedbackAudioComponents)
	{
		if (Audio.IsValid()) { Audio->Stop(); }
	}
	for (const TWeakObjectPtr<UNiagaraComponent>& Effect : FeedbackEffects)
	{
		if (Effect.IsValid()) { Effect->DeactivateImmediate(); }
	}
	FeedbackAudioComponents.Reset();
	FeedbackEffects.Reset();
	MissingFeedbackWarnings.Reset();
}

void AFightingCharacter::PublishLandingFeedback(const FFindFloorResult& Floor)
{
	if (!bLandingFeedbackPending || !Floor.IsWalkableFloor()) { return; }
	bLandingFeedbackPending = false;
	const AFightingGameMode* Mode = GetWorld()->GetAuthGameMode<AFightingGameMode>();
	LandingFeedbackMatch = IsValid(Mode) ? Mode->GetMatchState().Match : 0;
	LandingFeedbackRound = IsValid(Mode) ? Mode->GetRoundNumber() : 0;
	LandingFeedbackLocation = Floor.HitResult.ImpactPoint;
	LandingFeedbackNormal = Floor.HitResult.ImpactNormal;
	++LandingFeedbackSerial;
	bLandingPlaybackPending = true;
	if (bEnableCombatFeedback && IsValid(FeedbackSettings))
	{
		ReceiveLandingFeedback(LandingFeedbackLocation, LandingFeedbackNormal, LandingFeedbackSerial);
	}
	else
	{
		PlayLandingFeedback(LandingFeedbackSerial, FFightingLandingFeedbackSelection());
	}
	// Blueprint 事件只在本次同步呼叫期間有效；晚到回呼不可使用下一次接地資料。
	bLandingPlaybackPending = false;
}

void AFightingCharacter::PlayLandingFeedback(int32 LandingSerial, const FFightingLandingFeedbackSelection& Selection)
{
	if (!bLandingPlaybackPending || LandingSerial != LandingFeedbackSerial) { return; }
	bLandingPlaybackPending = false;
	const FRotator Rotation = FRotationMatrix::MakeFromZ(LandingFeedbackNormal).Rotator();
	int32 Sounds = 0;
	int32 Effects = 0;
	if (bEnableCombatFeedback && IsValid(FeedbackSettings))
	{
		auto WarnMissing = [this](const FName Asset)
		{
			if (!MissingFeedbackWarnings.Contains(Asset))
			{
				MissingFeedbackWarnings.Add(Asset);
				UE_LOG(LogTndaFighter, Warning, TEXT("LandingFeedback missing asset: actor=%s asset=%s settings=%s"),
					*GetName(), *Asset.ToString(), *GetPathNameSafe(FeedbackSettings));
			}
		};
		if (IsValid(Selection.Sound))
		{
			if (UAudioComponent* Audio = UGameplayStatics::SpawnSoundAtLocation(this, Selection.Sound,
				LandingFeedbackLocation, Rotation, Selection.Volume, Selection.Pitch, 0.0f,
				Selection.Attenuation))
			{
				FeedbackAudioComponents.Add(Audio);
				++Sounds;
			}
		}
		else { WarnMissing(TEXT("LandingSound")); }
		auto SpawnEffect = [this, &Rotation, &Effects](UNiagaraSystem* System, float Scale)
		{
			if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
				GetWorld(), System, LandingFeedbackLocation, Rotation, FVector(Scale)))
			{
				FeedbackEffects.Add(Effect);
				++Effects;
			}
		};
		if (IsValid(Selection.DustEffect))
		{
			SpawnEffect(Selection.DustEffect, Selection.DustScale);
		}
		else { WarnMissing(TEXT("LandingDustEffect")); }
		if (IsValid(Selection.RingEffect))
		{
			SpawnEffect(Selection.RingEffect, Selection.RingScale);
		}
		else { WarnMissing(TEXT("LandingRingEffect")); }
	}
	else if (bEnableCombatFeedback && !MissingFeedbackWarnings.Contains(TEXT("FeedbackSettings")))
	{
		MissingFeedbackWarnings.Add(TEXT("FeedbackSettings"));
		UE_LOG(LogTndaFighter, Warning, TEXT("LandingFeedback missing settings: actor=%s"), *GetName());
	}
	UE_LOG(LogTndaFighter, Log,
		TEXT("LandingFeedbackPlayed: actor=%s match=%d round=%d sounds=%d effects=%d location=%s normal=%s"),
		*GetName(), LandingFeedbackMatch, LandingFeedbackRound, Sounds, Effects,
		*LandingFeedbackLocation.ToCompactString(), *LandingFeedbackNormal.ToCompactString());
}

void AFightingCharacter::PublishCombatFeedback(const FAttackHitCandidate& Candidate, AFightingCharacter* Target, EFightingContactFeedbackKind Kind)
{
	if (!bEnableCombatFeedback)
	{
		return;
	}
	FFightingCombatFeedback Feedback;
	if (const AFightingGameMode* Mode = GetWorld()->GetAuthGameMode<AFightingGameMode>())
	{
		Feedback.Match = Mode->GetMatchState().Match;
		Feedback.Round = Mode->GetRoundNumber();
	}
	Feedback.AttackSequence = static_cast<int64>(AttackSequenceSerial);
	Feedback.Attacker = this;
	Feedback.Target = Target;
	Feedback.AttackMontage = CurrentAttack.Montage;
	Feedback.Kind = Kind;
	Feedback.Location = Candidate.ContactLocation;
	Feedback.Normal = Candidate.ContactNormal;
	UE_LOG(LogTndaFighter, Log, TEXT("CombatFeedback: kind=%d match=%d round=%d attacker=%s target=%s attack=%s sequence=%lld location=%s normal=%s"),
		static_cast<int32>(Kind), Feedback.Match, Feedback.Round, *GetName(), *GetNameSafe(Target), *GetNameSafe(Feedback.AttackMontage),
		Feedback.AttackSequence, *Feedback.Location.ToCompactString(), *Feedback.Normal.ToCompactString());
	OnCombatFeedback.Broadcast(Feedback);
	ReceiveCombatFeedback(Feedback);
}

bool AFightingCharacter::TryApplyHit(const FAttackHitCandidate& Candidate)
{
	AFightingCharacter* Target = Candidate.Target.Get();
	UCapsuleComponent* Hurtbox = Candidate.Hurtbox.Get();
	const FName HurtboxBone = Candidate.HurtboxBone;
	const float ContactMontageTime = Candidate.MontageTime;
	const bool bCompensated = Candidate.bCompensated;
	if (!IsRoundFight()) { return false; }
	FName ActualHurtboxBone = NAME_None;
	const bool bIsOpponent = IsValid(Target) && Target != this && Target == GetOpponent();
	if (bIsOpponent)
	{
		Target->TryGetHurtboxBone(Hurtbox, ActualHurtboxBone);
	}
	const bool bAlreadyHit = bIsOpponent && HitCharacters.Contains(TWeakObjectPtr<AFightingCharacter>(Target));
	const bool bTargetEnded = bIsOpponent && IsCombatStateEnded(Target->GetCombatState());
	const EHitRule Rule = EvaluateHitRule(IsAttacking(), bIsOpponent, bTargetEnded, CurrentAttack.Hurtboxes, ActualHurtboxBone, bAlreadyHit);
	if (Rule != EHitRule::Hit || ActualHurtboxBone != HurtboxBone)
	{
		UE_LOG(LogTndaFighter, Verbose,
			TEXT("Hit ignored: attacker=%s target=%s component=%s montage_time=%g rule=%d"),
			*GetName(), *GetNameSafe(Target), *GetNameSafe(Hurtbox), ContactMontageTime, static_cast<int32>(Rule));
		return false;
	}

	// Damage 在候選實際結算時才查表（ADR-0002）；查不到不扣血也不加入集合，後續合法候選仍可重試。
	FTndaDamage Damage;
	if (!UTndaDamageReader::TryGetDamage(GetGameInstance(), CurrentAttack.DamageId, Damage))
	{
		UE_LOG(LogTndaFighter, Warning,
			TEXT("Hit ignored: attacker=%s command=%d damage_id=%d target=%s montage_time=%g reason=damage row unavailable"),
			*GetName(), CurrentAttack.Id, CurrentAttack.DamageId, *Target->GetName(), ContactMontageTime);
		return false;
	}

	HitCharacters.Add(Target);
	LastHitHurtbox = Hurtbox;
	LastHitTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : -1.0f;
	// 命中當下呼叫與每幀 Defending 更新相同的意圖判定；CPU 覆寫已由角色介面納入，這裡不再讀任何指令靜態物件。
	const EFightingDefenseSource DefenseSource = Target->EvaluateDefenseIntent();
	const bool bDefenseHit = DefenseSource != EFightingDefenseSource::None;
	// 命中分類與幀優勢交換在任何狀態改變前記錄，受擊方的攻擊階段仍是命中當下的值（Week 11）。
	// 保留回傳的分類，供下方未被防禦的命中決定破招加成；防禦命中的受擊方不在出招中，分類必為 None（combo-scaling-counter）。
	const EFightingHitClassification HitClassification = RecordExchangeHit(Target, bDefenseHit);
	if (EvaluateHitOutcome(bDefenseHit, Damage.Hitstun, 1) == EHitOutcome::Guard)
	{
		Target->OnHitResolved(DefenseSource, 0);
		// 格擋也是有效命中：遞增震動序號讓鏡頭震動；格擋不推拉（hit-push-shake）。
		++CameraShakeEventSerial;
		// 防禦硬直與傷害在同一列（ADR-0005）：命中當下查表取得幀數；Blockstun 為 0 時防住但不硬直、不播反應。
		Target->QueueStun(ECombatState::Blockstun, Damage.Blockstun);
		UE_LOG(LogTndaFighter, Log,
			TEXT("Guard: attacker=%s command=%d damage_id=%d target=%s hurtbox=%s montage_time=%.6f compensated=%d source=%d blockstun=%d"),
			*GetName(), CurrentAttack.Id, CurrentAttack.DamageId, *Target->GetName(), *HurtboxBone.ToString(), ContactMontageTime,
			bCompensated, static_cast<int32>(DefenseSource), Damage.Blockstun);
		PublishCombatFeedback(Candidate, Target, EFightingContactFeedbackKind::Block);
		return true;
	}
	// 連段計數（combo-scaling-counter，Week 12 移植）：在 ApplyDamage／QueueStun 改變任何狀態之前，以受擊方命中當下是否仍在 Hitstun
	// 判定延續或重新起算。硬直延後到同幀候選都結算後才套用，所以這裡讀到的一定是上一擊留下的狀態。
	const int32 ComboHit = ResolveComboHitCount(Target->GetCombatState() == ECombatState::Hitstun, Target->ReceivedComboHitCount);
	Target->ReceivedComboHitCount = ComboHit;
	// 連段遞減與破招獎勵：參數每次命中時才從 Project Settings 的 CDO 讀取（不快取），PIE 中改值下一擊就生效。
	// 兩個倍率相乘後只做一次小數處理，避免兩次進位誤差；Damage.Damage 維持 Damage 表原值。
	const UFightingComboSettings* ComboSettings = UFightingComboSettings::Get();
	const float ComboScale = ResolveComboScale(ComboHit, ComboSettings->ComboScalingStep, ComboSettings->ComboScalingFloor);
	const float CounterHitMultiplier = ResolveCounterHitDamageMultiplier(HitClassification, ComboSettings->CounterHitDamageMultiplier);
	const int32 HitstunFrames = ResolveHitstunFrames(Damage.Hitstun, HitClassification, ComboSettings->CounterHitBonusHitstunFrames);
	const int32 ScaledDamage = ResolveScaledDamage(Damage.Damage, ComboScale * CounterHitMultiplier, ComboSettings->DamageRounding);
	UFightingHealthComponent* TargetHealth = Target->GetHealthComponent();
	// 挑戰規則在連段遞減／破招之後套用：挑戰 2「把鐵壁逼出場」由 GameMode 把 CPU 的扣血量改為 0；硬直與受擊反應不變。
	AFightingGameMode* DamageRuleMode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
	const int32 RuledDamage = DamageRuleMode ? DamageRuleMode->ResolveChallengeDamage(Target, ScaledDamage) : ScaledDamage;
	const int32 Deducted = IsValid(TargetHealth) ? TargetHealth->ApplyDamage(RuledDamage) : 0;
	// 可觀察性（Week 12 格式）：連段第幾擊、原始傷害、倍率與加成、實際扣血與硬直。final 為遞減／破招後的傷害，
	// deducted 是 Health 實際扣掉的量（挑戰 2 為 0、生命值不足時被夾到剩餘 HP）；hitstun 與 base_hitstun 的差即破招硬直加成。
	UE_LOG(LogTndaFighter, Log,
		TEXT("ComboDamage: attacker=%s target=%s command=%d combo_hit=%d raw=%d combo_scale=%.2f class=%s counter_bonus=%.2f final=%d deducted=%d base_hitstun=%d hitstun=%d"),
		*GetName(), *Target->GetName(), CurrentAttack.Id, ComboHit, Damage.Damage, ComboScale,
		*StaticEnum<EFightingHitClassification>()->GetNameStringByValue(static_cast<int64>(HitClassification)),
		CounterHitMultiplier, ScaledDamage, Deducted, Damage.Hitstun, HitstunFrames);
	// 命中推拉（hit-push-shake）：一般命中都推，扣 0 也推（挑戰 2 鐵壁、挑戰 3 對方 HP 為 0 時仍會被打退）；
	// HitPushX=0 也呼叫，讓新命中停止受擊者尚未完成的舊推拉。受擊者在離地軌跡（越頂）期間不推，避免與軌跡推進互相干擾。
	if (!Target->IsAirborneArcActive()) { Target->InitHitPush(Damage.HitPushX, GetActorLocation()); }
	++CameraShakeEventSerial;
	// 挑戰 3 計分：記這一擊的傷害值（對方 HP 已是 0 時照樣計入）；格擋在上方的分支就返回，不會走到這裡。
	if (DamageRuleMode) { DamageRuleMode->RecordChallengeDamage(this, RuledDamage); }
	// 沒有生命值元件的角色不會歸零；以 1 表示仍存活，只依 Hitstun 決定是否硬直。
	int32 HealthAfter = IsValid(TargetHealth) ? TargetHealth->CurrentHealth : 1;
	// 挑戰 3「限時血量戰」：歸零不 KO。HP 先留在 0 並標記待回滿，等受擊方離開硬直後才逐步補滿（見 Tick）；
	// 這一擊照一般命中依 Hitstun 決定硬直，所以評估命中結果時視為仍存活（1）。
	if (IsValid(TargetHealth) && HealthAfter <= 0)
	{
		const AFightingGameMode* ChallengeMode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
		if (ChallengeMode && ChallengeMode->IsTimedHpBattle())
		{
			TargetHealth->BeginChallengeRefill();
			HealthAfter = 1;
		}
	}
	const EHitOutcome Outcome = EvaluateHitOutcome(false, HitstunFrames, HealthAfter);
	Target->OnHitResolved(EFightingDefenseSource::None, Deducted);
	if (Outcome == EHitOutcome::Hitstun)
	{
		// 破招加成後的幀數直接決定硬直計時器，幀優勢與 Frame Bar 讀同一個計時器，因此會自動反映加成。
		Target->QueueStun(ECombatState::Hitstun, HitstunFrames);
	}
	else if (Outcome == EHitOutcome::KnockedOut)
	{
		// 歸零那一擊不播挨打、不進 Hitstun；與硬直同樣延後到同幀雙方候選都結算後才套用，同幀雙倒才沒有勝方。
		Target->QueueKnockedOut(EFightingKnockOutCause::Depleted);
	}
	// DamageOnly 只扣血不改狀態。
	UE_LOG(LogTndaFighter, Log,
		TEXT("Hit: attacker=%s command=%d damage_id=%d damage=%d deducted=%d target=%s hurtbox=%s remaining=%d montage_time=%.6f compensated=%d hitstun=%d outcome=%d push=%g"),
		*GetName(), CurrentAttack.Id, CurrentAttack.DamageId, Damage.Damage, Deducted, *Target->GetName(), *HurtboxBone.ToString(),
		IsValid(TargetHealth) ? TargetHealth->CurrentHealth : 0, ContactMontageTime, bCompensated, HitstunFrames, static_cast<int32>(Outcome), Damage.HitPushX);
	PublishCombatFeedback(Candidate, Target, EFightingContactFeedbackKind::Hit);
#if !UE_BUILD_SHIPPING
	OnDebugHitResolved.Broadcast(this, Target, GFrameCounter);
#endif
	return true;
}

void AFightingCharacter::HandleWorldPostActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	// 這是全域 World 委派；PIE 可能同時存在多個 World，不能用別的 World 回呼推進本角色的判定時間。
	if (World != GetWorld())
	{
		return;
	}
	// Actor 與 Mesh 更新完才保存雙方本幀端點，避免拿一方的新姿勢對另一方的上一幀姿勢掃掠。
	AFightingCharacter* Target = GetOpponent();
	if (IsValid(Target))
	{
		// 雙方都訂閱此委派；較大 ID 不能先擷取尚未完成推擠的位置。
		if (GetUniqueID() > Target->GetUniqueID())
		{
			return;
		}
		ResolveAttackRootMotionPush();
		Target->EnsureCombatFrame();
	}
	EnsureCombatFrame();
	// 先以同一幀的雙方快照取得各自候選，再更動命中集合或 HP；互擊不應由回呼先後決定。
	// Own／Other 以目前負責結算的 this 為基準，不固定代表玩家／CPU；任一側都可能因 ID 較小執行到這裡。
	// ProcessFrameAttack 會推進該攻擊的已處理進度，並回傳本次 Active 區間最早的接觸；此階段尚未扣血。
	// TOptional 為空表示這次沒有可結算候選，例如未出招、已命中過、沒有接觸或判定已停用，不一定是揮空。
	// OwnCandidate：this 的攻擊碰到對手，候選內的 Target 是外層的 Target。
	const TOptional<FAttackHitCandidate> OwnCandidate = ProcessFrameAttack();
	// OtherCandidate：改以對手自己的招式、播放進度與命中紀錄評估；候選內的 Target 在正常配對下是 this。
	// 即使 OwnCandidate 為空，對手仍可能打中 this，所以另一側必須獨立評估；對手失效時則給空候選。
	const TOptional<FAttackHitCandidate> OtherCandidate = IsValid(Target) ? Target->ProcessFrameAttack() : TOptional<FAttackHitCandidate>();
	// 候選保存受擊角色／膠囊的弱參照、部位名與攻擊者的接觸 Montage 秒數；bCompensated 表示接觸早於本次評估終點。
	// 兩份 MontageTime 分別屬於不同攻擊的時間軸，不能直接比較大小來決定誰先扣血。
	// 幾何接觸還不是傷害；TryApplyHit 會重驗對手、允許部位與本招去重，並於此刻查 Damage 表。
	// IsSet 只代表存在候選；弱參照可能失效、Damage 也可能查不到，是否接受命中仍由 TryApplyHit 決定。
	if (OwnCandidate.IsSet())
	{
		const FAttackHitCandidate& Candidate = OwnCandidate.GetValue();
		// 由 this 結算自己的攻擊，使用 this 的 Damage ID 與去重集合，扣的是 Candidate.Target 的 HP。
		TryApplyHit(Candidate);
	}
	// 兩個 if 彼此獨立，允許同幀互擊；第一筆命中未成立，也不影響另一筆候選繼續嘗試結算。
	if (OtherCandidate.IsSet() && IsValid(Target))
	{
		const FAttackHitCandidate& Candidate = OtherCandidate.GetValue();
		// 此處外層 Target 是攻擊者，Candidate.Target 才是受擊者；必須由對手呼叫，才能使用對手的招式資料。
		Target->TryApplyHit(Candidate);
	}
	// 出界與命中擊倒同樣只排入：雙方都以本幀開始時的戰鬥狀態評估，同幀雙方出界（或一方出界、一方歸零）才都落敗而沒有勝方。
	// 放在命中之後，同幀 HP 歸零與出界都成立時成因記為 Depleted。
	QueueRingOutIfOutsideArena();
	if (IsValid(Target))
	{
		Target->QueueRingOutIfOutsideArena();
	}
	// 命中候選已全部依各自攻擊資料結算後才進入硬直或擊倒，確保同幀互擊不因先後順序被取消。
	ApplyPendingStun();
	if (IsValid(Target))
	{
		Target->ApplyPendingStun();
	}
	// 雙方的命中、出界及擊倒全部完成後才提交；不能在首個 KO 通知搶先決定勝方。
	if (AFightingGameMode* Mode = World->GetAuthGameMode<AFightingGameMode>())
	{
		Mode->SubmitResolvedRound(Mode->GetRoundNumber(), this);
	}
	// 雙方擊倒都套用後才判勝負：同幀雙倒時兩邊都已是 KnockedOut，沒有人進 Victory。
	ResolveMatchOutcome();
	if (IsValid(Target))
	{
		Target->ResolveMatchOutcome();
	}
	// 正常結束或取消先留下截止進度；最後一段候選結算完才清掉本招資料與命中去重集合。
	if (bPendingAttackFinish)
	{
		FinishAttack(false);
	}
	if (IsValid(Target) && Target->bPendingAttackFinish)
	{
		Target->FinishAttack(false);
	}
	// 命中、硬直、勝負與收招都套用後才檢查幀優勢，先恢復的一方才會以本幀最終狀態被看見。
	UpdateFrameAdvantage();
	if (IsValid(Target))
	{
		Target->UpdateFrameAdvantage();
	}
	// 傳送標記要留到雙方完成軌跡檢查，才能阻止跨傳送位置補出不存在的接觸；下一幀再重新起算。
	bCombatFrameTeleported = false;
	if (IsValid(Target))
	{
		Target->bCombatFrameTeleported = false;
	}
}

void AFightingCharacter::HandleRootTransformUpdated(USceneComponent* Component, EUpdateTransformFlags UpdateFlags, ETeleportType Teleport)
{
	if (Teleport != ETeleportType::None)
	{
		bCombatFrameTeleported = true;
	}
}

void AFightingCharacter::TeleportSucceeded(bool bIsATest)
{
	Super::TeleportSucceeded(bIsATest);
	if (!bIsATest)
	{
		bCombatFrameTeleported = true;
	}
}

TOptional<AFightingCharacter::FAttackHitCandidate> AFightingCharacter::ProcessFrameAttack()
{
#if !UE_BUILD_SHIPPING
	if (bCollectCombatTrace)
	{
		CombatTraceSegments.Reset();
	}
#endif
	if (!IsAttacking())
	{
		return {};
	}
	UAnimInstance* AnimInstance = AttackAnimInstance.Get();
	FAnimMontageInstance* Instance = IsValid(AnimInstance) ? AnimInstance->GetMontageInstanceForID(AttackInstanceId) : nullptr;
	TOptional<FAttackHitCandidate> Candidate;
	if (PendingAttackStopPosition.IsSet())
	{
		// 取消當下已保存截止點；在同幀雙方姿勢可用後只結算截止前的部分。
		bAttackDetectionClosed = false;
		Candidate = ProcessAttackProgress(PendingAttackStopPosition.GetValue());
		bAttackDetectionClosed = true;
		PendingAttackStopPosition.Reset();
	}
	else if (PendingAttackEndPosition.IsSet())
	{
		Candidate = ProcessAttackProgress(PendingAttackEndPosition.GetValue());
		PendingAttackEndPosition.Reset();
	}
	else if (Instance != nullptr && Instance->Montage == CurrentAttack.Montage)
	{
		Candidate = ProcessAttackProgress(Instance->GetPosition());
	}
	return Candidate;
}

#if !UE_BUILD_SHIPPING
void AFightingCharacter::SetCombatTraceDebugEnabled(bool bEnabled)
{
	bCollectCombatTrace = bEnabled;
	if (!bEnabled)
	{
		CombatTraceSegments.Reset();
	}
}
#endif

AFightingCharacter::FCombatFrame AFightingCharacter::CaptureCombatFrame() const
{
	FCombatFrame Frame;
	Frame.WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : -1.0f;
	Frame.MeshTransform = IsValid(GetMesh()) ? GetMesh()->GetComponentTransform() : FTransform::Identity;
	Frame.SkeletalMesh = IsValid(GetMesh()) ? GetMesh()->GetSkeletalMeshAsset() : nullptr;
	if (IsAttacking())
	{
		Frame.AttackInstanceId = AttackInstanceId;
		if (PendingAttackStopPosition.IsSet())
		{
			Frame.MontagePosition = PendingAttackStopPosition.GetValue();
		}
		else if (PendingAttackEndPosition.IsSet())
		{
			Frame.MontagePosition = PendingAttackEndPosition.GetValue();
		}
		else if (UAnimInstance* AnimInstance = AttackAnimInstance.Get())
		{
			if (const FAnimMontageInstance* Instance = AnimInstance->GetMontageInstanceForID(AttackInstanceId))
			{
				Frame.MontagePosition = Instance->GetPosition();
			}
		}
	}
	const TConstArrayView<FName> Names = TndaCommandData::HurtboxNames();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Frame.Hurtboxes) && Index < Names.Num(); ++Index)
	{
		UCapsuleComponent* Capsule = FindHurtbox(Names[Index]);
		if (!IsValid(Capsule))
		{
			continue;
		}
		FCombatCapsuleFrame& Shape = Frame.Hurtboxes[Index];
		Shape.Component = Capsule;
		Shape.Transform = Capsule->GetComponentTransform();
		Shape.Radius = Capsule->GetScaledCapsuleRadius();
		Shape.HalfSegment = FMath::Max(0.0, Capsule->GetScaledCapsuleHalfHeight() - Shape.Radius);
		const FVector Offset = Shape.Transform.GetRotation().GetAxisZ() * Shape.HalfSegment;
		Shape.Start = Capsule->GetComponentLocation() - Offset;
		Shape.End = Capsule->GetComponentLocation() + Offset;
	}
	return Frame;
}

void AFightingCharacter::EnsureCombatFrame()
{
	const float WorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : -1.0f;
	if (WorldTime <= CurrentCombatFrame.WorldTime + UE_KINDA_SMALL_NUMBER)
	{
		return;
	}
	PreviousCombatFrame = CurrentCombatFrame;
	CurrentCombatFrame = CaptureCombatFrame();
}

TOptional<AFightingCharacter::FAttackHitCandidate> AFightingCharacter::ProcessAttackProgress(float CurrentMontagePosition)
{
	if (!IsAttacking() || bContinuousHitDetectionSuppressed || bAttackDetectionClosed)
	{
		return {};
	}
	if (!IsValid(GetMesh()) || GetMesh()->GetAnimInstance() != AttackAnimInstance.Get()
		|| GetMesh()->GetSkeletalMeshAsset() != AttackSkeletalMesh.Get())
	{
		bContinuousHitDetectionSuppressed = true;
		UE_LOG(LogTndaFighter, Warning,
			TEXT("Continuous hit detection disabled: actor=%s command=%d montage=%s reason=playback mesh or skeleton replaced"),
			*GetName(), CurrentAttack.Id, *GetNameSafe(CurrentAttack.Montage));
		return {};
	}
	if (!FMath::IsFinite(CurrentMontagePosition))
	{
		bContinuousHitDetectionSuppressed = true;
		return {};
	}
	const float CurrentWorldTime = IsValid(GetWorld()) ? GetWorld()->GetTimeSeconds() : LastProcessedWorldTime;
	UAnimInstance* AnimInstance = AttackAnimInstance.Get();
	const FAnimMontageInstance* Instance = IsValid(AnimInstance) ? AnimInstance->GetMontageInstanceForID(AttackInstanceId) : nullptr;
	const float CurrentPlayRate = Instance ? FMath::Abs(Instance->GetPlayRate()) : LastObservedMontagePlayRate;
	const float ElapsedGameTime = FMath::Max(0.0f, CurrentWorldTime - LastProcessedWorldTime);
	const float MeshRate = IsValid(GetMesh()) ? FMath::Abs(GetMesh()->GlobalAnimRateScale) : 1.0f;
	const float MaxContinuousAdvance = ElapsedGameTime * FMath::Max(CurrentPlayRate, LastObservedMontagePlayRate) * MeshRate + 0.05f;
	const AFightingCharacter* Target = GetOpponent();
	if (bCombatFrameTeleported || (IsValid(Target) && Target->bCombatFrameTeleported)
		|| CurrentMontagePosition + UE_KINDA_SMALL_NUMBER < LastProcessedMontagePosition
		|| CurrentMontagePosition - LastProcessedMontagePosition > MaxContinuousAdvance)
	{
		// 倒退或瞬間跳段都不連接舊軌跡；正常低 FPS 與長幀仍以實際遊戲時間保留補判。
		LastProcessedMontagePosition = CurrentMontagePosition;
		LastProcessedWorldTime = CurrentWorldTime;
		LastObservedMontagePlayRate = CurrentPlayRate;
		return {};
	}
	if (CurrentMontagePosition <= LastProcessedMontagePosition + UE_KINDA_SMALL_NUMBER)
	{
		return {};
	}

	const float PreviousMontagePosition = LastProcessedMontagePosition;
	LastProcessedMontagePosition = CurrentMontagePosition;
	LastProcessedWorldTime = CurrentWorldTime;
	LastObservedMontagePlayRate = CurrentPlayRate;
	return EvaluateAttackInterval(PreviousMontagePosition, CurrentMontagePosition);
}

bool AFightingCharacter::SetOpponent(AFightingCharacter* InOpponent)
{
	// 1. 這個入口只接受當次對局的單一對手；GameMode 負責分別呼叫雙方，本函式不替另一方配對。
	if (!IsValid(InOpponent) || InOpponent == this)
	{
		return false;
	}

	if (Opponent.IsValid() && Opponent.Get() != InOpponent)
	{
		// 當次對局不支援換目標；呼叫端必須先處理重複角色或重新配對生命週期。
		return false;
	}

	if (Opponent.Get() == InOpponent)
	{
		// 重複指定相同對手不重設方向歷史，避免已經平滑轉向中的角色重新觸發首次瞬間對正。
		return true;
	}

	// 2. 新參照建立時，舊方向與面向完成旗標都不能沿用；第一次有效方向由下方初始化取得。
	Opponent = InOpponent;
	LastValidOpponentDirection = FVector::ZeroVector;
	bHasValidOpponentDirection = false;
	bHasDesiredFacingYaw = false;
	bHasAppliedFacing = false;
	// 配對當下先取得方向，讓同一幀後續的攝影機、推擠與測試移動可使用一致資料。
	RefreshOpponentDirection();
	UpdateFacing(0.0f);
	return true;
}

bool AFightingCharacter::TryGetCombatMidpoint(FVector& OutCombatMidpoint) const
{
	// 每次以雙方當下世界位置求中點，讓攝影機能取得移動後結果；弱參照失效時清空輸出並回報失敗。
	const AFightingCharacter* CurrentOpponent = Opponent.Get();
	if (!IsValid(CurrentOpponent))
	{
		OutCombatMidpoint = FVector::ZeroVector;
		return false;
	}

	OutCombatMidpoint = CalculateCombatMidpoint(GetActorLocation(), CurrentOpponent->GetActorLocation());
	return true;
}

bool AFightingCharacter::TryGetOpponentDirection(FVector& OutDirection) const
{
	// 此入口提供最後有效方向；即使仍保有數值，對手已失效時也不能把那個歷史方向當作當前配對結果。
	if (!Opponent.IsValid() || !bHasValidOpponentDirection)
	{
		OutDirection = FVector::ZeroVector;
		return false;
	}

	OutDirection = LastValidOpponentDirection;
	return true;
}

bool AFightingCharacter::IsRoundFight() const
{
	const AFightingGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
	return IsValid(Mode) && Mode->IsRoundFight();
}

void AFightingCharacter::CloseRoundCombat()
{
	ClearCommandBuffer(TEXT("RoundOver"));
	DeactivateHitbox();
	ClearAttackTrails();
	bAttackDetectionClosed = true;
	ConsumeMovementInputVector();
	ClearAttackMovementIntent();
}

void AFightingCharacter::ResetRoundCombat()
{
	EndHitPush();
	bLandingFeedbackPending = false;
	bLandingPlaybackPending = false;
	++LandingFeedbackSerial;
	ClearCombatFeedback();
	++StunGeneration;
	GetWorld()->GetTimerManager().ClearTimer(StunTimer);
	const bool bRestorePawnResponse = IsAirborneArcActive();
	ReleaseAttackPlayback(true);
	ReleaseReactionPlayback(true);
	// 已釋放的淡出 instance 仍可能停在 KO／Victory 或送出根位移；重設需一併停止其視覺播放。
	if (UAnimInstance* Anim = GetMesh()->GetAnimInstance()) { Anim->Montage_Stop(0.0f); }
	if (bRestorePawnResponse) { GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, AirborneSavedPawnResponse); }
	AirbornePhase = EFightingAirbornePhase::None;
	bAirborneArcUsed = bAirborneHorizontalBlocked = bAirborneOpponentAhead = false;
	AirborneTakeoff = AirborneDirection = FVector::ZeroVector;
	AirborneLandingScale = AirborneLoggedLandingScale = 1.0f;
	HaltActiveMotion();
	GetCharacterMovement()->RootMotionParams.Clear();
	GetCharacterMovement()->CurrentRootMotion.Clear();
	AttackRootMotionWorldTime = GroundMovementStartWorldTime = LastPairPushWorldTime = -1.0f;
	AttackRootMotionStart = AttackRootMotionRequested = GroundMovementStart = FVector::ZeroVector;
	bClearRootVelocityNextTick = false;
	PendingKnockOutCause = KnockOutCause = EFightingKnockOutCause::None;
	ExchangeDefender.Reset();
	RecentExchangeDefender.Reset();
	bExchangeLastGuard = false;
	ExchangeLastCommandId = 0;
	LastFrameAdvantage = FFightingFrameAdvantage();
	LastReceivedHitClassification = EFightingHitClassification::None;
	LastReceivedHitClassificationTime = -1.0;
	ReceivedComboHitCount = 0;
	LastResolvedReactionType = EFightingReactionType::None;
	LastResolvedDefenseSource = EFightingDefenseSource::None;
	LastHitHurtbox.Reset();
	LastHitTime = -1.0f;
	PreviousCombatFrame = CurrentCombatFrame = FCombatFrame();
	bCombatFrameTeleported = false;
#if !UE_BUILD_SHIPPING
	CombatTraceSegments.Reset();
#endif
	LastValidOpponentDirection = FVector::ZeroVector;
	bHasValidOpponentDirection = bHasDesiredFacingYaw = bHasAppliedFacing = false;
	Health->ResetToMaxHealth();
	// 唯一終態例外；普通 SetCombatState 的限制仍保留。序列計數不歸零，避免新回合重用舊身分。
	UE_LOG(LogTndaFighter, Log, TEXT("Combat state: actor=%s from=%s to=Neutral reason=RoundReset"),
		*GetName(), *UEnum::GetValueAsString(CombatState));
	CombatState = ECombatState::Neutral;
}

bool AFightingCharacter::IsInNormalGroundState() const
{
	// 面向、推擠與出招共用這個資格判斷。戰鬥狀態是第一道門：只有 Neutral／Defending 可行動；
	// 攻擊鎖定涵蓋淡出期間（Attacking 直到 OnMontageEnded 才回 Neutral）。
	// 其他 Montage 只在仍為 active 時暫停地面規則；正在 Blend Out 的不算，
	// 因為 IsAnyMontagePlaying 會把淡出中的 instance 也計入，硬直到期後反應淡出那 0.15 秒會多鎖一段，
	// 違反「計時器是解除鎖定的唯一依據、動畫只負責視覺」（ADR-0005）。Root Motion 仍會暫停規則；
	// 沒有 AnimInstance 本身不阻止地面規則，出招時才另外要求有效播放者。
	const UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
	const UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	return IsRoundFight() && IsCombatStateActionable(CombatState) && IsValid(MovementComponent)
		&& MovementComponent->IsMovingOnGround()
		&& !IsPlayingRootMotion()
		&& (!IsValid(AnimInstance) || AnimInstance->GetCurrentActiveMontage() == nullptr);
}

FVector AFightingCharacter::CalculateCombatMidpoint(const FVector& FirstLocation, const FVector& SecondLocation)
{
	// 保留 Z 的完整三維中點；焦點高度及垂直追蹤限制由攝影機另加，不混入這個共用位置計算。
	return (FirstLocation + SecondLocation) * 0.5f;
}

bool AFightingCharacter::UpdateHorizontalOpponentDirection(
	const FVector& CharacterLocation,
	const FVector& OpponentLocation,
	FVector& InOutLastValidDirection)
{
	// 1. 對手方向只定義於地面 XY，跳躍高度不應改變前／後語意或水平面向。
	FVector HorizontalOffset = OpponentLocation - CharacterLocation;
	HorizontalOffset.Z = 0.0f;
	if (HorizontalOffset.SizeSquared() <= FMath::Square(MinimumOpponentDirectionDistanceCm))
	{
		// 2. 過近時位置誤差容易翻轉方向，因此不覆寫最後有效值；若從未取得方向，則回傳失敗。
		return !InOutLastValidDirection.IsNearlyZero();
	}

	InOutLastValidDirection = HorizontalOffset.GetSafeNormal();
	return true;
}

ERelativeDirection AFightingCharacter::ClassifyRelativeDirection(
	const FVector& WorldMovementDirection,
	const FVector& OpponentDirection)
{
	// 1. 先投影到 XY 並各自正規化，使分類只受方向夾角影響，不受搖桿強度或對手距離影響。
	FVector HorizontalMovement = WorldMovementDirection;
	HorizontalMovement.Z = 0.0f;
	HorizontalMovement = HorizontalMovement.GetSafeNormal();

	FVector HorizontalOpponentDirection = OpponentDirection;
	HorizontalOpponentDirection.Z = 0.0f;
	HorizontalOpponentDirection = HorizontalOpponentDirection.GetSafeNormal();

	if (HorizontalMovement.IsNearlyZero() || HorizontalOpponentDirection.IsNearlyZero())
	{
		return ERelativeDirection::Neutral;
	}

	// 2. 以對手方向為正軸，正投影是前進 6、負投影是後退 4；±0.1 邊界及區間內皆為中立，
	// 避免幾乎垂直的側移因浮點微量誤差跳成前後。無有效向量時已在上方直接回到中立。
	const double DirectionDot = FVector::DotProduct(HorizontalMovement, HorizontalOpponentDirection);
	if (DirectionDot > RelativeDirectionDotThreshold)
	{
		return ERelativeDirection::Forward6;
	}

	if (DirectionDot < -RelativeDirectionDotThreshold)
	{
		return ERelativeDirection::Backward4;
	}

	return ERelativeDirection::Neutral;
}

void AFightingCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// 受擊推拉在記錄本幀地面移動起點之前推進，推拉位移不會被當成主動移動參與攻擊位移的接觸協調。
	TickHitPush(DeltaSeconds);
	GroundMovementStartWorldTime = GetWorld()->GetTimeSeconds();
	GroundMovementStart = GetActorLocation();
	// 離地軌跡先推進或落地，UpdateAttack 才能依本幀是否仍在離地期間決定要不要因離地收招。
	UpdateAirborneArc();
	// 先處理攻擊播放者失效或資格喪失，再更新方向與面向，讓後者依本幀最新的鎖定狀態決定能否轉身。
	UpdateAttack();
	UpdateReaction();
	// 防禦意圖每幀在命中結算（World PostActorTick）之前更新，Debug 看到的 Defending 與結算讀的是同一判定。
	UpdateDefendingState();
	RefreshOpponentDirection();
	UpdateFacing(DeltaSeconds);
	UpdateChallengeRefill(DeltaSeconds);
}

void AFightingCharacter::UpdateChallengeRefill(float DeltaSeconds)
{
	// 區域變數不可叫 Health：會遮蔽同名成員（C4458，專案視為錯誤）。
	UFightingHealthComponent* RefillHealth = GetHealthComponent();
	if (!IsValid(RefillHealth) || !RefillHealth->IsChallengeRefillPending()) { return; }
	// 只在回合進行中且可行動（Neutral／Defending，已離開受擊硬直）時推進；連段中被持續壓制時血條維持在 0，
	// 連段結束、角色站穩才開始在 ChallengeRefillSeconds 內補滿，與格鬥遊戲訓練模式「連段結束才回血」一致。
	if (!IsRoundFight() || !IsCombatStateActionable(GetCombatState())) { return; }
	const AFightingGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AFightingGameMode>() : nullptr;
	RefillHealth->TickChallengeRefill(DeltaSeconds, Mode ? Mode->GetChallengeRefillSeconds() : 1.0f);
}

void AFightingCharacter::InitHitPush(float Distance, const FVector& AttackerLocation)
{
	// 新推拉一律取代舊推拉：先清掉尚未完成的進度，HitPushX=0 的命中也因此能停止舊推拉。
	EndHitPush();
	// 方向 = 攻擊者位置 − 受擊者位置，只取水平分量，避免高低差把角色壓進地面或抬離地面。
	FVector TowardAttacker = AttackerLocation - GetActorLocation();
	TowardAttacker.Z = 0.0;
	// 推拉距離為 0，或雙方水平位置幾乎重疊而無法決定方向時，維持停止狀態。
	if (FMath::IsNearlyZero(Distance) || !TowardAttacker.Normalize())
	{
		return;
	}
	// 正值沿「朝攻擊者」方向（拉近），負值反向（推遠）。這裡只記錄要求，實際移動由 TickHitPush 逐幀完成。
	HitPushTotalOffset = TowardAttacker * Distance;
	HitPushElapsed = 0.0f;
	bHitPushActive = true;
}

void AFightingCharacter::TickHitPush(float DeltaSeconds)
{
	if (!bHitPushActive)
	{
		return;
	}
	// 推拉途中進入越頂離地軌跡時由軌跡接管位置，推拉直接結束。
	if (IsAirborneArcActive())
	{
		EndHitPush();
		return;
	}
	// 本幀秒數限制為非負且不超過剩餘時間；最後一幀只補剩下的部分，累計位移恰好等於總位移。
	const float Remaining = HitPushDuration - HitPushElapsed;
	const float StepSeconds = FMath::Clamp(DeltaSeconds, 0.0f, Remaining);
	HitPushElapsed += StepSeconds;
	// 線性推進：本幀位移 = 總位移 × (本幀秒數 ÷ 總時長)。
	const FVector StepOffset = HitPushTotalOffset * (StepSeconds / HitPushDuration);
	// Sweep：以根膠囊掃掠移動，碰到場地牆或對手膠囊會停在接觸處，不穿越也不傳送；被擋住時實際距離可能比設定短。
	FHitResult Hit;
	AddActorWorldOffset(StepOffset, true, &Hit);
	if (Hit.bBlockingHit || HitPushElapsed >= HitPushDuration)
	{
		EndHitPush();
	}
}

void AFightingCharacter::EndHitPush()
{
	// 只清除推拉狀態，不還原位置：角色停在已移動到的地方。
	bHitPushActive = false;
	HitPushElapsed = 0.0f;
	HitPushTotalOffset = FVector::ZeroVector;
}

bool AFightingCharacter::TryExecuteCommand(FName Command, const TArray<int32>& Directions)
{
	return SubmitCommand(Command, Directions) == EFightingCommandResult::Started;
}

EFightingCommandResult AFightingCharacter::SubmitCommand(FName Command, const TArray<int32>& Directions)
{
	const auto Reject = [this, Command](const TCHAR* Reason)
	{
		UE_LOG(LogTndaFighter, Verbose, TEXT("Command rejected: actor=%s attack=%s reason=%s"), *GetName(), *Command.ToString(), Reason);
		return EFightingCommandResult::Rejected;
	};
	if (!IsRoundFight()) { return Reject(TEXT("round is not Fight")); }
	UpdateAttack();
	if (!Opponent.IsValid() || !GetWorld()) { return Reject(TEXT("opponent or world unavailable")); }
	// 對戰已結束：終態自己不接受任何指令；對手已擊倒時也不再起手或預約後續，勝方只等本招收尾。
	if (IsCombatStateEnded(CombatState) || IsCombatStateEnded(Opponent->GetCombatState())) { return Reject(TEXT("match ended")); }
	if (IsAttacking())
	{
		RefreshAttackTiming();
		if (!CommandBuffer.IsPending(GetWorld()->GetTimeSeconds())) { ClearCommandBuffer(TEXT("Expired")); }
		if (!IsCommandPreorderOpen()) { return Reject(TEXT("preorder closed")); }
		FTndaCommand Candidate;
		// 受理只檢查存在有效候選；消耗時仍會重新讀取，不能把 Candidate 存入預約。
		if (!UTndaCommandReader::TrySelectLinkedCommand(GetGameInstance(), Command, Directions, CurrentAttack.Link, Candidate)
			|| Candidate.Montage == CurrentAttack.Montage)
		{
			return Reject(TEXT("no valid linked candidate"));
		}
		const bool bReplaced = !CommandBuffer.Attack.IsNone();
		CommandBuffer.Submit(Command, Directions, GetWorld()->GetTimeSeconds(), true);
		GetWorldTimerManager().SetTimer(CommandBufferTimer,
			FTimerDelegate::CreateUObject(this, &AFightingCharacter::ExpireCommandBuffer, CommandBuffer.Generation),
			static_cast<float>(FFightingCommandBuffer::Lifetime), false);
		UE_LOG(LogTndaFighter, Verbose, TEXT("Command buffered: actor=%s attack=%s generation=%llu replaced=%d lifetime=0.5"),
			*GetName(), *Command.ToString(), CommandBuffer.Generation, bReplaced);
		if (IsCommandLinkOpen()) { return ConsumeCommandBuffer() ? EFightingCommandResult::Started : EFightingCommandResult::Rejected; }
		return EFightingCommandResult::Buffered;
	}
	ClearCommandBuffer(TEXT("Idle"));
	if (!IsInNormalGroundState()) { return Reject(TEXT("not in normal ground state")); }
	FTndaCommand Selected;
	return UTndaCommandReader::TrySelectCommand(GetGameInstance(), Command, Directions, Selected) && StartAttack(Command, MoveTemp(Selected), false)
		? EFightingCommandResult::Started : Reject(TEXT("selection or playback preparation failed"));
}

bool AFightingCharacter::StartAttack(FName Command, FTndaCommand Selected, bool bHandoff)
{
	// 1. 普通起手與連招共用準備流程；先讀取本招 Notify 的素材秒數，避免沿用前一招的窗口。
	// 此時只寫入區域變數，資料或播放設定不合法就返回，尚不清掉原攻擊狀態。
	FFightingAttackTiming SelectedTiming;
	TArray<FString> TimingErrors;
	if (!FFightingAttackTiming::ReadMontage(Selected.Montage, SelectedTiming, TimingErrors))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Attack rejected: actor=%s reason=invalid animation configuration: %s"),
			*GetName(), *FString::Join(TimingErrors, TEXT("; ")));
		return false;
	}
	// 2. 確認目前播放者、Montage 基本結構與正向播放速率；交接還必須沿用同一 AnimInstance。
	// 交接拒絕相同 Montage，讓新舊播放可分別取得 instance，避免重播同一資產干擾舊招生命週期。
	UAnimInstance* AnimInstance = IsValid(GetMesh()) ? GetMesh()->GetAnimInstance() : nullptr;
	if (!IsValid(AnimInstance) // 角色身上沒有動畫藍圖，沒東西能播動畫。
		|| !IsValid(Selected.Montage) // 這招沒填 Montage；先擋住，下面幾行才不會讀到空指標。
		|| Selected.Montage->GetPlayLength() <= 0.0f // Montage 長度是 0，引擎也會拒播。
		|| Selected.Montage->SlotAnimTracks.IsEmpty() // Montage 裡沒有動畫軌，播了也看不到動作（引擎不會擋這種）。
		|| !Selected.Montage->GetSkeleton() // Montage 沒指定骨架，引擎會拒播。
		|| !FMath::IsFinite(Selected.PlayRate) // 速度是 NaN 或無限大；這種值下一行的 <= 0 擋不掉，要另外檢查。
		|| Selected.PlayRate <= 0.0f // 速度 0 會卡住不動，負數會倒著播；攻擊只能正著播。
		|| (bHandoff && (AnimInstance != AttackAnimInstance.Get() // 連招時動畫藍圖被換掉了；舊招還在舊的那個上面，新招接不上。
		|| Selected.Montage == CurrentAttack.Montage))	// 連招不能接同一個 Montage，否則同一份動畫同時播兩次，分不清哪個是舊招。
		) 
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Attack rejected: actor=%s command=%s montage=%s reason=invalid animation configuration"),
			*GetName(), *Command.ToString(), *GetNameSafe(Selected.Montage));
		return false;
	}
	// 普通起手不得搶占仍為 active 的 Montage；只有合法交接允許在原招仍播放時建立下一招。
	// 正在 Blend Out 的反應 Montage 不算佔用：硬直已由計時器解除，新招以自身 Blend In 與淡出交叉混合。
	if (!bHandoff && AnimInstance->GetCurrentActiveMontage() != nullptr)
	{
		return false;
	}

	// 3. 先嘗試建立新播放，回傳長度與 active instance 都有效後，才提交角色的攻擊狀態。
	// bStopAllMontages=false 不要求停止所有 Montage；舊招的身分與清理留到下方交接階段處理。
	const float Duration = AnimInstance->Montage_Play(Selected.Montage, Selected.PlayRate, EMontagePlayReturnType::MontageLength, 0.0f, false);
	FAnimMontageInstance* Instance = AnimInstance->GetActiveInstanceForMontage(Selected.Montage);
	if (Duration <= 0.0f || Instance == nullptr)
	{
		// 若只建立了部分播放結果，立即停止該 instance，不留下尚未被角色認領的攻擊動畫。
		if (Instance != nullptr)
		{
			Instance->Stop(FAlphaBlend(0.0f));
		}
		UE_LOG(LogTndaFighter, Warning, TEXT("Attack rejected: actor=%s command=%s montage=%s reason=playback failed"),
			*GetName(), *Command.ToString(), *GetNameSafe(Selected.Montage));
		return false;
	}

	// 4. 新播放已建立才交接舊招；維持攻擊鎖定，避免連招中途短暫回到可移動／自動面向狀態。
	if (bHandoff)
	{
		FAnimMontageInstance* Previous = GetAttackInstance();
		if (Previous)
		{
			Previous->OnMontageEnded.Unbind();
			Previous->OnMontageBlendingOutStarted.Unbind();
			// 舊姿勢可以淡出，舊根位移不能在新招建立後繼續貢獻；禁用計數只屬於這個舊 instance。
			StopCurrentAttackRootMotion();
		}
		// 停止舊 instance 的根位移後，才讓舊通知失效；交接全程不呼叫 FinishAttack。
		AttackInstanceId = INDEX_NONE;
		DeactivateHitbox();
		ClearAttackTrails();
		// 命中去重以單招為單位；下一招必須能再次命中同一對手。
		HitCharacters.Reset();
		if (Previous)
		{
			// 新招使用自身 BlendIn；舊招同時以自身 BlendOut 退場，形成連招交接的 crossfade。
			Previous->Stop(Previous->Montage->BlendOut);
		}
	}
	// 5. 清除已消耗的預約與 Timer，再提交新招的窗口、播放身分及資料副本。
	// CurrentAttack 固定當次選招結果；後續資料表 Reimport 不會改寫這次攻擊的欄位。
	ClearCommandBuffer(TEXT("AttackStarted"));
	AttackTiming = SelectedTiming;
	AttackPhase = EFightingAttackPhase::Startup;
	bAirborneArcUsed = false;
	bAttackInterrupted = false;
	bAttackBlendOutConfirmed = false;
	bAttackRootMotionStopped = false;
	AttackAnimInstance = AnimInstance;
	AttackInstanceId = Instance->GetInstanceID();
	CurrentCommand = Command;
	CurrentAttack = MoveTemp(Selected);
	// 收招轉向設定在起招時保存：正常收招會先清除 CurrentAttack，收招當下已讀不到本招資料。
	bFaceOpponentOnEndThisAttack = CurrentAttack.bFaceOpponentOnEnd;
	// 出招時一定要面對對手：待機起手與連段交接都在第一幀瞬轉，不沿用攻擊前（或越頂落地後）的舊面向。
	SnapFacingToOpponent(bHandoff ? TEXT("AttackHandoff") : TEXT("AttackStart"));
	// 6. 攻擊序列代表整組連招：普通起手才換號，交接沿用，讓 CPU 能追蹤同一組是否收尾。
	// 零保留給「沒有有效攻擊」，溢位後也必須跳過。
	if (!bHandoff)
	{
		++AttackSequenceSerial;
		if (AttackSequenceSerial == 0) { ++AttackSequenceSerial; }
	}
	// 交接時狀態已是 Attacking，SetCombatState 會視為同狀態不記錄；只有普通起手才真正從 Neutral／Defending 轉入。
	SetCombatState(ECombatState::Attacking, bHandoff ? TEXT("AttackHandoff") : TEXT("AttackStarted"));
	// 7. 從本次實際播放起點準備姿勢與判定形狀快照；長幀跨過 Active 時仍能補查已播放軌跡。
	PrepareContinuousHitDetection(Instance->GetPosition());
	// 攝影機啟用序號以每招為單位，連招也換號，才能辨識下一招重新提出的構圖要求。
	++CameraShotActivationSerial;
	if (CameraShotActivationSerial == 0) { ++CameraShotActivationSerial; }
	// 8. 回呼同時綁定播放者與 instance ID；延遲抵達的舊淡出／結束事件不能收掉新招。
	Instance->OnMontageEnded.BindUObject(this, &AFightingCharacter::HandleAttackEnded, AttackAnimInstance, AttackInstanceId);
	Instance->OnMontageBlendingOutStarted.BindUObject(this, &AFightingCharacter::HandleAttackBlendingOut, AttackAnimInstance, AttackInstanceId);
	// 9. Montage 使用 AnimBP 既有 RootMotionFromMontagesOnly；這次播放不再禁用其根位移。
	// 10. 清掉尚未消耗的輸入、目前速度／加速度及衍生類別的推擠意圖，避免出招首幀仍沿舊輸入滑動。
	// 此處不改移動模式或關閉碰撞，重力與場地限制仍照常生效。
	ConsumeMovementInputVector();
	GetCharacterMovement()->StopMovementImmediately();
	ClearAttackMovementIntent();
	UE_LOG(LogTndaFighter, Verbose, TEXT("Attack started: actor=%s command=%s id=%d keys=%s montage=%s rate=%g owner=%s instance=%d"),
		*GetName(), *CurrentCommand.ToString(), CurrentAttack.Id, *CurrentAttack.Keys, *GetNameSafe(Instance->Montage),
		CurrentAttack.PlayRate, *AnimInstance->GetName(), AttackInstanceId);
	return true;
}

void AFightingCharacter::CancelAttack()
{
	// 只對原播放者內的指定 instance 請求中斷，不使用「停止所有 Montage」以免影響其他動作。
	// 播放者或 instance 已遺失時由 UpdateAttack 的清理路徑解鎖，這裡不猜測替代播放。
	UAnimInstance* AnimInstance = AttackAnimInstance.Get();
	FAnimMontageInstance* Instance = AnimInstance ? AnimInstance->GetMontageInstanceForID(AttackInstanceId) : nullptr;
	if (!IsAttacking()) { ClearCommandBuffer(); return; }
	if (Instance == nullptr) { FinishAttack(true); return; }
	// 自己發起中斷時立即清理；不能等可能排入下一次動畫更新的淡出委派。
	HandleAttackBlendingOut(Instance->Montage, true, AttackAnimInstance, AttackInstanceId);
	if (Instance->IsStopped())
	{
		return;
	}
	UE_LOG(LogTndaFighter, Verbose, TEXT("Attack cancel: actor=%s command=%s montage=%s instance=%d"),
		*GetName(), *CurrentCommand.ToString(), *GetNameSafe(Instance->Montage), AttackInstanceId);
	// Stop 可能立即進入結束回呼；先以取消時的實際進度結算並關閉本次候選。
	PendingAttackStopPosition = Instance->GetPosition();
	bAttackDetectionClosed = true;
	// Stop 只開始淡出，不能在此解除鎖定；已淡出的播放不重新設定剩餘時間。
	Instance->Stop(Instance->Montage->BlendOut);
}

void AFightingCharacter::HandleAttackBlendingOut(UAnimMontage* Montage, bool bInterrupted, TWeakObjectPtr<UAnimInstance> PlaybackOwner, int32 InstanceId)
{
	if (!IsAttacking() || AttackAnimInstance != PlaybackOwner || AttackInstanceId != InstanceId) { return; }
	StopCurrentAttackRootMotion();
	bAttackBlendOutConfirmed = true;
	if (!bInterrupted)
	{
		// 自然淡出的結果在 Notify 之後才到；仍於本次更新的有效窗口處理，不額外延遲一幀。
		UpdateAttack();
		return;
	}
	bAttackInterrupted = true;
	AttackPhase = EFightingAttackPhase::Recovery;
	ClearCommandBuffer(TEXT("Interrupted"));
	DeactivateHitbox();
	ClearAttackTrails();
}

FAnimMontageInstance* AFightingCharacter::GetAttackInstance() const
{
	UAnimInstance* AnimInstance = AttackAnimInstance.Get();
	return AnimInstance ? AnimInstance->GetMontageInstanceForID(AttackInstanceId) : nullptr;
}

bool AFightingCharacter::IsAttackPlaybackConfirmed() const
{
	const FAnimMontageInstance* Instance = GetAttackInstance();
	// UE 先派 Notify 再派 Montage 委派，且 IsStopped 同時涵蓋自然淡出；等待結果才能安全區分。
	return Instance && (!Instance->IsStopped() || bAttackBlendOutConfirmed);
}

float AFightingCharacter::GetAttackPosition() const
{
	const FAnimMontageInstance* Instance = GetAttackInstance();
	return Instance ? Instance->GetPosition() : 0.0f;
}

bool AFightingCharacter::IsCommandPreorderOpen() const
{
	// 越頂這類招式的 Preorder 標記只描述時間上允許；沒越過對手時窗口視為未開，CPU 的後續流程與玩家輸入看到的是同一個判定。
	return IsRoundFight() && IsAttacking() && !bAttackInterrupted && !CurrentAttack.Link.IsEmpty() && IsAttackPlaybackConfirmed()
		&& AttackPhase < EFightingAttackPhase::Recovery
		&& AttackTiming.CanPreorder(GetAttackPosition())
		&& (!RequiresCrossedGate() || HasCrossedOpponent());
}

bool AFightingCharacter::IsCommandLinkOpen() const
{
	// Enable Notify 在動畫更新中派送，而落地分開要到下一個 Actor Tick 才完成；只看標記時間會在仍重疊、仍為 Flying 時交接。
	// 因此越頂的接招窗口另要求離地軌跡已完全結束（含自然落下站穩）且腳下是擂台；未齊時只是「尚未開」，預約保留。
	return IsCommandPreorderOpen() && AttackTiming.CanLink(GetAttackPosition())
		&& (!RequiresCrossedGate() || (AirbornePhase == EFightingAirbornePhase::None && IsStandingOnArenaFloor()));
}

bool AFightingCharacter::RequiresCrossedGate() const
{
	return AttackTiming.IsNoDamage() && AttackTiming.HasAirborne();
}

bool AFightingCharacter::HasCrossedOpponent() const
{
	if (!IsAttacking() || !AttackTiming.HasAirborne() || !bAirborneArcUsed || !bAirborneOpponentAhead) { return false; }
	// 以雙方當下位置判定，不用每 Tick 稍後才更新的 LastValidOpponentDirection（落地分開當幀它還是分開前的值）。
	FVector Direction;
	return TryGetCurrentOpponentDirection(Direction) && IsCrossed(AirborneDirection, Direction);
}

bool AFightingCharacter::TryGetCurrentOpponentDirection(FVector& OutDirection) const
{
	const AFightingCharacter* Other = GetOpponent();
	if (!IsValid(Other)) { return false; }
	OutDirection = LastValidOpponentDirection;
	return UpdateHorizontalOpponentDirection(GetActorLocation(), Other->GetActorLocation(), OutDirection);
}

bool AFightingCharacter::IsCrossed(const FVector& TakeoffDirection, const FVector& OpponentDirection)
{
	const FVector Takeoff = TakeoffDirection.GetSafeNormal2D();
	const FVector Toward = OpponentDirection.GetSafeNormal2D();
	return !Takeoff.IsNearlyZero() && !Toward.IsNearlyZero() && FVector::DotProduct(Takeoff, Toward) < 0.0f;
}

const AActor* AFightingCharacter::GetStandingFloorActor() const
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!IsValid(Movement) || !Movement->IsMovingOnGround() || !Movement->CurrentFloor.IsWalkableFloor()) { return nullptr; }
	const AActor* FloorActor = Movement->CurrentFloor.HitResult.GetActor();
	return IsValid(FloorActor) ? FloorActor : nullptr;
}

bool AFightingCharacter::IsStandingOnArenaFloor() const
{
	const AActor* FloorActor = GetStandingFloorActor();
	return FloorActor != nullptr && FloorActor->ActorHasTag(TndaFighterActorTags::ArenaFloor);
}

void AFightingCharacter::RefreshAttackTiming()
{
	if (!IsAttacking() || bAttackInterrupted || !AttackTiming.IsValid()) { return; }
	const float Position = GetAttackPosition();
	const EFightingAttackPhase NewPhase = AttackTiming.PhaseAt(Position);
	// 排隊的舊事件或外部倒移位置不能使當次階段倒退，也不能再打開傷害。
	if (NewPhase > AttackPhase)
	{
		AttackPhase = NewPhase;
		UE_LOG(LogTndaFighter, Verbose, TEXT("Attack phase: actor=%s id=%d phase=%s frame=%.3f"),
			*GetName(), CurrentAttack.Id, *UEnum::GetValueAsString(AttackPhase), Position * 60.0f);
	}
	if (NewPhase >= EFightingAttackPhase::Link) { DeactivateHitbox(true); }
	if (NewPhase >= EFightingAttackPhase::Recovery) { ClearCommandBuffer(TEXT("Disable")); }
}

void AFightingCharacter::GetCommandBufferStatus(FName& Attack, TArray<int32>& Directions, float& Remaining) const
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	Remaining = static_cast<float>(CommandBuffer.Remaining(Now));
	Attack = Remaining > 0.0f ? CommandBuffer.Attack : NAME_None;
	Directions = Remaining > 0.0f ? CommandBuffer.Directions : TArray<int32>();
}

bool AFightingCharacter::IsCurrentAttackNotify(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) const
{
	const auto* Context = EventReference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
	return IsAttacking() && !bAttackInterrupted && Animation && Animation == CurrentAttack.Montage
		&& Context && Context->MontageInstanceID == AttackInstanceId && IsValid(GetMesh())
		&& GetMesh()->GetAnimInstance() == AttackAnimInstance.Get() && IsAttackPlaybackConfirmed();
}

void AFightingCharacter::HandleCommandLinkNotify(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	if (!IsCurrentAttackNotify(Animation, EventReference)) { return; }
	UpdateAttack();
	if (!IsCurrentAttackNotify(Animation, EventReference)) { return; }
	RefreshAttackTiming();
	if (IsCommandLinkOpen() && !CommandBuffer.Attack.IsNone()) { ConsumeCommandBuffer(); }
}

bool AFightingCharacter::ConsumeCommandBuffer()
{
	if (!GetWorld() || !CommandBuffer.IsPending(GetWorld()->GetTimeSeconds()) || !IsCommandLinkOpen())
	{
		ClearCommandBuffer(TEXT("ConsumeExpiredOrClosed"));
		return false;
	}
	const FName Command = CommandBuffer.Attack;
	const TArray<int32> Directions = CommandBuffer.Directions;
	ClearCommandBuffer(TEXT("Consumed"));
	FTndaCommand Selected;
	const int32 SourceId = CurrentAttack.Id;
	// 交接成功時 StartAttack 會依「出招時一定要面對對手」瞬轉朝向對手（原本只有越頂交接才轉，已併入）。
	const bool bStarted = UTndaCommandReader::TrySelectLinkedCommand(GetGameInstance(), Command, Directions, CurrentAttack.Link, Selected)
		&& StartAttack(Command, MoveTemp(Selected), true);
	UE_LOG(LogTndaFighter, Verbose, TEXT("Command link consumed: actor=%s from=%d attack=%s started=%d current=%d"),
		*GetName(), SourceId, *Command.ToString(), bStarted, CurrentAttack.Id);
	return bStarted;
}

void AFightingCharacter::ClearCommandBuffer(FName Reason)
{
	if (!CommandBuffer.Attack.IsNone())
	{
		UE_LOG(LogTndaFighter, Verbose, TEXT("Command buffer cleared: actor=%s generation=%llu reason=%s"),
			*GetName(), CommandBuffer.Generation, Reason.IsNone() ? TEXT("External") : *Reason.ToString());
	}
	CommandBuffer.Clear();
	if (GetWorld()) { GetWorldTimerManager().ClearTimer(CommandBufferTimer); }
}

void AFightingCharacter::ExpireCommandBuffer(uint64 Generation)
{
	if (!GetWorld() || CommandBuffer.Generation != Generation) { return; }
	const double Remaining = CommandBuffer.Remaining(GetWorld()->GetTimeSeconds());
	if (Remaining <= 0.0)
	{
		ClearCommandBuffer(TEXT("TimerExpired"));
	}
	else
	{
		// 世界與 Timer 的浮點累積可能讓回呼略早；重新排剩餘時間，不能留下不再自動清除的預約。
		GetWorldTimerManager().SetTimer(CommandBufferTimer,
			FTimerDelegate::CreateUObject(this, &AFightingCharacter::ExpireCommandBuffer, Generation), static_cast<float>(Remaining), false);
	}
}

void AFightingCharacter::HandleAttackEnded(UAnimMontage* Montage, bool bInterrupted, TWeakObjectPtr<UAnimInstance> PlaybackOwner, int32 InstanceId)
{
	// 結束事件可能延後到達；核對綁定時保存的播放者與 instance ID，避免同資產的舊事件清掉後來的新攻擊。
	if (!IsAttacking() || AttackAnimInstance != PlaybackOwner || AttackInstanceId != InstanceId)
	{
		return;
	}
	UE_LOG(LogTndaFighter, Verbose, TEXT("Attack ended: actor=%s command=%s montage=%s instance=%d interrupted=%d"),
		*GetName(), *CurrentCommand.ToString(), *GetNameSafe(Montage), InstanceId, bInterrupted);
	if (Montage == CurrentAttack.Montage && !bAttackDetectionClosed)
	{
		// 收尾事件可能早於對手本幀動畫；先保存真實截止點，留待 World 後段共同結算。
		if (!bInterrupted)
		{
			PendingAttackEndPosition = Montage->GetPlayLength();
		}
		else if (UAnimInstance* AnimInstance = PlaybackOwner.Get())
		{
			if (FAnimMontageInstance* Instance = AnimInstance->GetMontageInstanceForID(InstanceId))
			{
				PendingAttackEndPosition = Instance->GetPosition();
			}
		}
	}
	bPendingAttackFinish = true;
}

void AFightingCharacter::HandleReactionEnded(UAnimMontage* Montage, bool bInterrupted, TWeakObjectPtr<UAnimInstance> PlaybackOwner, int32 InstanceId)
{
	// 結束回呼只釋放播放身分；硬直長度由 Damage 表計時，動畫先播完只代表角色已停在待機姿勢。
	if (ReactionInstanceId == INDEX_NONE || ReactionAnimInstance != PlaybackOwner || ReactionInstanceId != InstanceId)
	{
		return;
	}
	UE_LOG(LogTndaFighter, Verbose, TEXT("Reaction ended: actor=%s montage=%s instance=%d interrupted=%d stun_remaining=%.3f"),
		*GetName(), *GetNameSafe(Montage), InstanceId, bInterrupted, GetStunRemainingSeconds());
	ReleaseReactionPlayback(false);
}

void AFightingCharacter::QueueKnockedOut(EFightingKnockOutCause Cause)
{
	// 擊倒優先於同幀任何硬直，且不看幀數；同幀 HP 歸零與出界都成立時保留先排入的成因，結果同樣是落敗。
	if (PendingStunState == ECombatState::KnockedOut)
	{
		return;
	}
	PendingStunState = ECombatState::KnockedOut;
	PendingStunFrames = 0;
	PendingKnockOutCause = Cause;
}

void AFightingCharacter::QueueStun(ECombatState StunState, int32 Frames)
{
	// 硬直為 0 的命中只扣血（或只防住），不排入硬直也不播反應；已排入擊倒時不被硬直覆蓋。
	if (!IsCombatStateStunned(StunState) || Frames <= 0 || PendingStunState == ECombatState::KnockedOut)
	{
		return;
	}
	PendingStunState = StunState;
	PendingStunFrames = Frames;
}

void AFightingCharacter::ApplyPendingStun()
{
	if (PendingStunState == ECombatState::Neutral)
	{
		return;
	}
	const ECombatState StunState = PendingStunState;
	const int32 Frames = PendingStunFrames;
	const EFightingKnockOutCause Cause = PendingKnockOutCause;
	PendingStunState = ECombatState::Neutral;
	PendingStunFrames = 0;
	PendingKnockOutCause = EFightingKnockOutCause::None;
	if (StunState == ECombatState::KnockedOut)
	{
		BeginKnockedOut(Cause);
		return;
	}
	BeginStun(StunState, Frames);
}

void AFightingCharacter::BeginStun(ECombatState StunState, int32 Frames)
{
	// 命中結果已在同幀候選結算時成立；即使資產或播放者失敗，也不能回滾 HP 或防禦結果，硬直仍照常倒數。
	UAnimMontage* Montage = StunState == ECombatState::Blockstun ? DefenseMontage.Get() : HitReactionMontage.Get();
	const TCHAR* ReactionName = StunState == ECombatState::Blockstun ? TEXT("Guard") : TEXT("Hit");
	// 進入硬直時讓舊攻擊按新反應的 Blend In 退場，避免先以零秒 Stop 產生姿勢跳變。
	// Montage 無效時改用舊攻擊自己的 Blend Out，仍能維持命中成立後的安全收尾。
	const FAlphaBlend FallbackBlend(0.1f);
	const FAlphaBlend& ReactionBlendIn = IsValid(Montage) ? Montage->BlendIn : FallbackBlend;
	const UAnimMontage* AttackMontage = CurrentAttack.Montage.Get();
	// 只釋放播放，不先回 Neutral：稍後的轉移才能把真實來源（Attacking 或前一次硬直）記進 Log。
	StopAttackMontage(IsValid(Montage) ? Montage->BlendIn : IsValid(AttackMontage) ? AttackMontage->BlendOut : FallbackBlend);
	ClearAttackTrails();
	// 硬直中再被命中：舊反應以自身 Blend Out 退場後從頭重播，計時器稍後以新值重新起算，不累加。
	StopReactionMontage(ReactionBlendIn);
	const float Seconds = ConvertDesignFramesToSeconds(Frames);
	SetCombatState(StunState, ReactionName);
	if (UWorld* World = GetWorld())
	{
		// 同一個 handle 重新 SetTimer 就是重新起算；World 計時器使用遊戲時間，暫停時不前進。
		// 到期時間落在 k/60，固定 60Hz 步進時累加誤差會讓計時器晚一幀；與攻擊時間共用邊界容差提前到期。
		const float TimerSeconds = Seconds > FFightingAttackTiming::BoundaryTolerance ? Seconds - FFightingAttackTiming::BoundaryTolerance : Seconds;
		const uint64 Generation = ++StunGeneration;
		World->GetTimerManager().SetTimer(StunTimer, FTimerDelegate::CreateWeakLambda(this, [this, Generation]()
		{
			if (Generation == StunGeneration) { HandleStunExpired(); }
		}), TimerSeconds, false);
	}
	HaltActiveMotion();
	UE_LOG(LogTndaFighter, Log, TEXT("Stun: actor=%s state=%s frames=%d seconds=%.3f"),
		*GetName(), *UEnum::GetValueAsString(StunState), Frames, Seconds);
	// 資產缺失或播放失敗不回滾命中，也不留下永久鎖定：計時器仍會在到期時解除。
	StartReactionMontage(Montage, ReactionName);
}

void AFightingCharacter::StopAttackMontage(const FAlphaBlend& BlendOut)
{
	if (!IsAttacking())
	{
		return;
	}
	FAnimMontageInstance* AttackInstance = AttackAnimInstance.IsValid()
		? AttackAnimInstance->GetMontageInstanceForID(AttackInstanceId) : nullptr;
	if (AttackInstance != nullptr)
	{
		AttackInstance->Stop(BlendOut);
	}
	ReleaseAttackPlayback(false);
}

void AFightingCharacter::StopReactionMontage(const FAlphaBlend& FallbackBlend)
{
	if (ReactionInstanceId == INDEX_NONE)
	{
		return;
	}
	FAnimMontageInstance* PreviousReaction = ReactionAnimInstance.IsValid()
		? ReactionAnimInstance->GetMontageInstanceForID(ReactionInstanceId) : nullptr;
	if (PreviousReaction != nullptr)
	{
		const UAnimMontage* PreviousMontage = ActiveReactionMontage.Get();
		PreviousReaction->Stop(IsValid(PreviousMontage) ? PreviousMontage->BlendOut : FallbackBlend);
	}
	ReleaseReactionPlayback(false);
}

void AFightingCharacter::HaltActiveMotion()
{
	ConsumeMovementInputVector();
	GetCharacterMovement()->StopMovementImmediately();
	ClearAttackMovementIntent();
}

bool AFightingCharacter::StartReactionMontage(UAnimMontage* Montage, const TCHAR* Label)
{
	UAnimInstance* AnimInstance = IsValid(GetMesh()) ? GetMesh()->GetAnimInstance() : nullptr;
	if (!IsValid(Montage) || !IsValid(AnimInstance))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("%s reaction unavailable: actor=%s montage=%s reason=invalid animation configuration"),
			Label, *GetName(), *GetNameSafe(Montage));
		return false;
	}
	// 不讓 Montage_Play 再次停止所有 Slot；呼叫端已對自己的攻擊／舊反應使用明確 Blend Out，
	// 新 Montage 由資產的 Blend In 自然進場，結尾由資產 Auto Blend Out、到期時的 Blend Out 或（結束動作）停在末幀。
	const float Duration = AnimInstance->Montage_Play(Montage, 1.0f, EMontagePlayReturnType::MontageLength, 0.0f, false);
	FAnimMontageInstance* Instance = AnimInstance->GetActiveInstanceForMontage(Montage);
	if (Duration <= 0.0f || Instance == nullptr)
	{
		if (Instance != nullptr)
		{
			Instance->Stop(FAlphaBlend(0.0f));
		}
		UE_LOG(LogTndaFighter, Warning, TEXT("%s reaction unavailable: actor=%s montage=%s reason=playback failed"),
			Label, *GetName(), *GetNameSafe(Montage));
		return false;
	}
	ReactionAnimInstance = AnimInstance;
	ReactionInstanceId = Instance->GetInstanceID();
	ActiveReactionMontage = Montage;
	Instance->OnMontageEnded.BindUObject(this, &AFightingCharacter::HandleReactionEnded, ReactionAnimInstance, ReactionInstanceId);
	UE_LOG(LogTndaFighter, Verbose, TEXT("%s reaction started: actor=%s montage=%s instance=%d"),
		Label, *GetName(), *GetNameSafe(Montage), ReactionInstanceId);
	return true;
}

void AFightingCharacter::HandleStunExpired()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StunTimer);
	}
	// 動畫比硬直長：先解除回呼再以資產 Blend Out 收掉；已播完則 instance 早已消失，角色停在待機。
	UAnimInstance* AnimInstance = ReactionAnimInstance.Get();
	FAnimMontageInstance* Instance = AnimInstance ? AnimInstance->GetMontageInstanceForID(ReactionInstanceId) : nullptr;
	const UAnimMontage* Montage = ActiveReactionMontage.Get();
	ReleaseReactionPlayback(false);
	if (Instance != nullptr && !Instance->IsStopped())
	{
		Instance->Stop(IsValid(Montage) ? Montage->BlendOut : FAlphaBlend(0.15f));
	}
	if (IsInReaction())
	{
		// 以 Neutral 假定狀態評估意圖，直接從硬直一次轉移到 Neutral 或 Defending（持續後退的玩家、覆寫 on 的 CPU）。
		ReturnToIdle(TEXT("StunExpired"));
	}
}

void AFightingCharacter::ReleaseReactionPlayback(bool bStopPlayback)
{
	UAnimInstance* AnimInstance = ReactionAnimInstance.Get();
	FAnimMontageInstance* Instance = AnimInstance ? AnimInstance->GetMontageInstanceForID(ReactionInstanceId) : nullptr;
	ReactionAnimInstance.Reset();
	ReactionInstanceId = INDEX_NONE;
	ActiveReactionMontage.Reset();
	PendingStunState = ECombatState::Neutral;
	PendingStunFrames = 0;
	if (Instance != nullptr)
	{
		Instance->OnMontageEnded.Unbind();
		if (bStopPlayback)
		{
			Instance->Stop(FAlphaBlend(0.0f));
		}
	}
}

void AFightingCharacter::FinishAttack(bool bStopPlayback)
{
	// 收招轉向只在「自然收招」：非強制清理（bStopPlayback）、非取消（bAttackInterrupted）、仍在攻擊中（受擊會先轉入硬直）。
	// 必須在 ReleaseAttackPlayback 清掉本招資料與保存值之前判斷。
	const bool bFaceOnNaturalEnd = !bStopPlayback && !bAttackInterrupted && IsAttacking() && bFaceOpponentOnEndThisAttack;
	ReleaseAttackPlayback(bStopPlayback);
	if (bFaceOnNaturalEnd) { SnapFacingToOpponent(TEXT("AttackEnd")); }
	// 只在仍是 Attacking 時離開；被命中打斷的攻擊由 BeginStun 直接轉入硬直，不經這裡。
	// 正常收尾時對手已擊倒就進 Victory（等本招完整收尾的勝方），否則依當下意圖一次轉到 Neutral 或 Defending；
	// EndPlay 清理時對手與輸入可能已失效，一律回 Neutral。
	if (IsAttacking())
	{
		const AFightingCharacter* Other = GetOpponent();
		if (bStopPlayback)
		{
			SetCombatState(ECombatState::Neutral, TEXT("AttackCleanup"));
		}
		else if (IsValid(Other) && Other->GetCombatState() == ECombatState::KnockedOut && !IsSettledRoundDraw(GetWorld()))
		{
			EnterVictory(TEXT("AttackFinishedAfterKnockout"));
		}
		else
		{
			ReturnToIdle(TEXT("AttackFinished"));
		}
	}
}

void AFightingCharacter::ReleaseAttackPlayback(bool bStopPlayback)
{
	// 1. 先保留原播放 instance 的查找結果，供清理委派與必要的強制停止使用。
	UAnimInstance* AnimInstance = AttackAnimInstance.Get();
	FAnimMontageInstance* Instance = AnimInstance ? AnimInstance->GetMontageInstanceForID(AttackInstanceId) : nullptr;
	// 2. Stop 可能產生立即或排程的回呼；先清除身分，任何舊事件都不能再改動狀態。
	AttackAnimInstance.Reset();
	AttackInstanceId = INDEX_NONE;
	CurrentCommand = NAME_None;
	CurrentAttack = FTndaCommand();
	bFaceOpponentOnEndThisAttack = false;
	ResetContinuousHitDetection();
	PendingAttackStopPosition.Reset();
	PendingAttackEndPosition.Reset();
	bPendingAttackFinish = false;
	ClearCommandBuffer(TEXT("AttackFinished"));
	AttackTiming = FFightingAttackTiming();
	AttackPhase = EFightingAttackPhase::Idle;
	bAttackInterrupted = false;
	bAttackBlendOutConfirmed = false;
	bAttackRootMotionStopped = false;
	// 正常結束與中斷都在此關閉 Hitbox 並清空命中集合，不只靠 NotifyEnd；下一招可以再次命中同一對手。
	DeactivateHitbox();
	HitCharacters.Reset();
	// 離地軌跡仍在空中就失去攻擊（受擊、強制收尾）：當場停止程式推進改為落下，不等下一個 Tick 才發現。
	if (AirbornePhase == EFightingAirbornePhase::Driven) { AbortAirborneArcDrive(TEXT("attack lost")); }
	if (Instance != nullptr)
	{
		// 3. 只清理仍存在的原 instance；instance 已銷毀時不碰其他播放，也不更改 AnimBP 或 Sequence 的全域設定。
		Instance->OnMontageEnded.Unbind();
		Instance->OnMontageBlendingOutStarted.Unbind();
		if (bStopPlayback)
		{
			// 播放者替換或 EndPlay 等強制清理不再等待淡出；一般 CancelAttack 則走資產自己的 BlendOut。
			Instance->Stop(FAlphaBlend(0.0f));
		}
	}
}

FTransform AFightingCharacter::ConstrainAttackRootMotion(const FTransform& WorldRootMotion, UCharacterMovementComponent* MovementComponent, float DeltaSeconds)
{
	// 重要：此函式不負責「啟用」或「抽取」Root Motion。StartAttack 不再於起招時呼叫 PushDisableRootMotion，
	// UE 才會先從 Montage 抽取根位移、轉成 WorldRootMotion，接著由 CharacterMovement 呼叫這個 post-convert hook。
	// 1. 這個委派可能收到非攻擊期間或其他 MovementComponent 的轉換結果；只有目前角色的攻擊根位移需要限制。
	// 其餘情況原樣回傳，避免改到一般 Root Motion 或外部移動流程。
	if (!IsAttacking() || MovementComponent != GetCharacterMovement())
	{
		return WorldRootMotion;
	}
	// 2. 輸入已是 CharacterMovement 轉成世界座標後的位移。保留 XY 平移，移除 Z 與根骨旋轉，
	// 讓場地碰撞、重力及角色面向仍由 CharacterMovement／共同面向規則控制。
	FTransform HorizontalMotion = WorldRootMotion;
	FVector Translation = HorizontalMotion.GetTranslation();
	Translation.Z = 0.0;
	HorizontalMotion.SetTranslation(Translation);
	HorizontalMotion.SetRotation(FQuat::Identity);
	// 3. 同一 World 幀可能多次轉換 Root Motion；第一次進入時保存原生移動前的位置並清空需求量，
	// 後續呼叫只累加，供接觸協調計算「本幀原本想走多少」而不重複套用位移。
	const float WorldTime = GetWorld()->GetTimeSeconds();
	if (AttackRootMotionWorldTime != WorldTime)
	{
		AttackRootMotionWorldTime = WorldTime;
		AttackRootMotionStart = GetActorLocation();
		AttackRootMotionRequested = FVector::ZeroVector;
	}
	AttackRootMotionRequested += Translation;
	// 4. 將受限 Transform 交回引擎，仍由原生 CharacterMovement 以 Sweep 處理本角色的實際移動與阻擋。
	return HorizontalMotion;
}

void AFightingCharacter::ResolveAttackRootMotionPush()
{
	if (!IsRoundFight()) { return; }
	// 1. 推擠只在同一 World 的既有配對內結算；雙方都可能從攝影機或 World 後段進入，
	// 因此先用共同時間戳把每一對角色限制為每幀一次。
	AFightingCharacter* Other = GetOpponent();
	if (!IsValid(Other) || !IsValid(GetWorld()) || Other->GetWorld() != GetWorld()) { return; }
	const float WorldTime = GetWorld()->GetTimeSeconds();
	if (LastPairPushWorldTime == WorldTime || Other->LastPairPushWorldTime == WorldTime) { return; }
	LastPairPushWorldTime = WorldTime;
	Other->LastPairPushWorldTime = WorldTime;
	// 2. 一般行走雙方仍由 1P 的 PrePhysics 既有規則處理；有攻擊參與時才在原生移動後協調。
	// 雙方必須仍在地面、可參與接觸協調並維持 Pawn Block，否則不代替離地或碰撞規則搬動角色。
	if (!IsAttacking() && !Other->IsAttacking()) { return; }
	// 被動推擠只看戰鬥狀態與落地：Neutral／Defending、Attacking、Hitstun／Blockstun 都可參與。
	// 硬直到期後反應 Montage 仍在 Blend Out，此時狀態已回 Neutral，不能因「有 Montage 播放」中止已成立的推擠；
	// KnockedOut／Victory 不參與被動推擠（規格對終態推擠沉默，本週決定：終態只受碰撞與重力）。
	const auto CanBePushed = [](const AFightingCharacter& Character)
	{
		return IsCombatStateActionable(Character.CombatState) || Character.IsAttacking() || Character.IsInReaction();
	};
	if (!GetCharacterMovement()->IsMovingOnGround() || !Other->GetCharacterMovement()->IsMovingOnGround()
		|| !CanBePushed(*this) || !CanBePushed(*Other)
		|| GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block
		|| Other->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
	{
		return;
	}
	// 3. 只在 Capsule 已接觸或落入 2 cm 數值容差時處理；Direction 是 this 指向對手的水平單位向量。
	FVector Direction = Other->GetActorLocation() - GetActorLocation();
	Direction.Z = 0.0f;
	const float Distance = Direction.Size();
	const float ContactDistance = GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ Other->GetCapsuleComponent()->GetScaledCapsuleRadius();
	if (Distance <= KINDA_SMALL_NUMBER || Distance > ContactDistance + 2.0f) { return; }
	Direction /= Distance;
	// 4. 還原雙方本幀的水平移動需求。攻擊者優先使用 ConstrainAttackRootMotion 累加的世界位移；
	// 一般行走者則由最後輸入、最大速度與 DeltaSeconds 推算，沒有本幀有效移動起點就視為零。
	const float DeltaSeconds = GetWorld()->GetDeltaSeconds();
	const auto MovementDemand = [WorldTime, DeltaSeconds](const AFightingCharacter& Character)
	{
		if (Character.AttackRootMotionWorldTime == WorldTime) { return Character.AttackRootMotionRequested; }
		if (!Character.IsInNormalGroundState() || Character.GroundMovementStartWorldTime != WorldTime)
		{
			return FVector::ZeroVector;
		}
		FVector Input = Character.GetCharacterMovement()->GetLastInputVector();
		Input.Z = 0.0f;
		return Input.GetClampedToMaxSize(1.0f) * Character.GetCharacterMovement()->GetMaxSpeed() * DeltaSeconds;
	};
	const FVector OwnDemand = MovementDemand(*this);
	const FVector OtherDemand = MovementDemand(*Other);
	const float OwnToward = FVector::DotProduct(OwnDemand, Direction);
	const float OtherToward = FVector::DotProduct(OtherDemand, -Direction);
	// 5. 把需求投影到雙方連線。雙方都朝彼此前進時交給原生 Pawn Block 對頂；雙方都未前進時無位移可傳遞。
	// 僅一方主動朝接觸面前進時，該方就是 Pusher，不以角色類型、招式或速度硬編優先權。
	if ((OwnToward > KINDA_SMALL_NUMBER && OtherToward > KINDA_SMALL_NUMBER)
		|| (OwnToward <= KINDA_SMALL_NUMBER && OtherToward <= KINDA_SMALL_NUMBER)) { return; }
	AFightingCharacter* Pusher = OwnToward > 0.0f ? this : Other;
	AFightingCharacter* Pushed = OwnToward > 0.0f ? Other : this;
	const FVector PushDirection = OwnToward > 0.0f ? Direction : -Direction;
	const FVector PusherDemand = OwnToward > 0.0f ? OwnDemand : OtherDemand;
	const FVector PusherStart = Pusher->AttackRootMotionWorldTime == WorldTime
		? Pusher->AttackRootMotionStart : Pusher->GroundMovementStart;
	// 6. 原生移動可能已完成部分需求；只把沿推擠方向尚未完成的差額傳給對手，避免把本幀 Root Motion 套用兩次。
	FVector AlreadyMoved = Pusher->GetActorLocation() - PusherStart;
	AlreadyMoved.Z = 0.0f;
	const float PushDistance = FVector::DotProduct(PusherDemand - AlreadyMoved, PushDirection);
	if (PushDistance <= KINDA_SMALL_NUMBER) { return; }
	// 7. 先以 Sweep 移動被推者，牆面或其他阻擋會把實際 Available 截短；完全動不了時，推動者也不再前進。
	const FVector PushedStart = Pushed->GetActorLocation();
	FHitResult PushedHit;
	Pushed->AddActorWorldOffset(PushDirection * PushDistance, true, &PushedHit, ETeleportType::None);
	FVector Available = Pushed->GetActorLocation() - PushedStart;
	Available.Z = 0.0f;
	if (Available.IsNearlyZero()) { return; }
	// 8. 推動者只跟進被推者實際騰出的距離，同樣使用 Sweep。若推動者自身另被阻擋，
	// 將無法跟進的差額從被推者退回，保持 Capsule 接觸且不憑空拉開間距。
	const FVector PusherFollowStart = Pusher->GetActorLocation();
	FHitResult PusherHit;
	Pusher->AddActorWorldOffset(Available, true, &PusherHit, ETeleportType::None);
	FVector Unmatched = Available - (Pusher->GetActorLocation() - PusherFollowStart);
	Unmatched.Z = 0.0f;
	if (!Unmatched.IsNearlyZero())
	{
		FHitResult RollbackHit;
		Pushed->AddActorWorldOffset(-Unmatched, true, &RollbackHit, ETeleportType::None);
	}
}

void AFightingCharacter::StopCurrentAttackRootMotion()
{
	// 重要：PushDisableRootMotion 現在是「收尾閥門」，只在淡出、外部 Stop 或接招交接時關閉舊 instance；
	// StartAttack 起招時不呼叫它，所以播放中的新招可以持續把 Root Motion 交給 CharacterMovement。
	// 1. 這些收尾路徑可能在相鄰回呼重複進入；旗標讓每個攻擊 instance 只停用一次。
	if (!bAttackRootMotionStopped)
	{
		// 2. 只操作目前由角色記錄的 Montage instance。PushDisableRootMotion 的計數屬於該 instance，
		// 不修改 AnimBP 的 RootMotionMode，也不會停掉新招或其他 Montage 的根位移。
		if (FAnimMontageInstance* Instance = GetAttackInstance())
		{
			Instance->PushDisableRootMotion();
			bAttackRootMotionStopped = true;
			// 3. 淡出通知可能發生在 CharacterMovement 已抽取本幀根位移之後；標記到下一次 UpdateAttack
			// 呼叫 StopMovementImmediately，清掉由舊 instance 留下的水平速度，避免收尾或交接後滑行。
			bClearRootVelocityNextTick = true;
		}
	}
}

void AFightingCharacter::UpdateAttack()
{
	if (bClearRootVelocityNextTick)
	{
		// Montage 可能在本幀 CharacterMovement 已抽取根位移後才開始淡出；下幀先清 Velocity，避免殘速滑行。
		GetCharacterMovement()->StopMovementImmediately();
		bClearRootVelocityNextTick = false;
	}
	// 無攻擊時不查找播放 instance；一般移動 Tick 保持輕量。
	if (!IsAttacking() || bPendingAttackFinish)
	{
		if (!CommandBuffer.Attack.IsNone()) { ClearCommandBuffer(); }
		return;
	}
	UAnimInstance* AnimInstance = AttackAnimInstance.Get();
	if (!IsValid(GetMesh()) || !IsValid(AnimInstance) || GetMesh()->GetAnimInstance() != AnimInstance
		|| AnimInstance->GetMontageInstanceForID(AttackInstanceId) == nullptr)
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Attack cleanup: actor=%s command=%s montage=%s instance=%d reason=playback owner or instance lost"),
			*GetName(), *CurrentCommand.ToString(), *GetNameSafe(CurrentAttack.Montage), AttackInstanceId);
		// 原播放者已更換或 instance 已消失，不能保證還有結束回呼；直接清理，避免角色永久鎖定。
		FinishAttack(true);
		return;
	}
	// 播放仍在但對手失效或角色離地時，要求正常中斷淡出；CancelAttack 的 IsStopped 檢查避免每幀延長淡出。
	// 離地軌跡是本招自己造成的離地：程式接管位移與落地時段結束後的自然落下期間都不算「意外離地」。
	if (!Opponent.IsValid() || (!GetCharacterMovement()->IsMovingOnGround() && !IsAirborneArcActive()))
	{
		CancelAttack();
	}
	if (FAnimMontageInstance* Instance = GetAttackInstance(); Instance && Instance->IsStopped())
	{
		// 外部 Stop 的委派可能尚未派送；先阻止下一次動畫更新從淡出 instance 再抽根位移。
		StopCurrentAttackRootMotion();
	}
	if (!IsAttackPlaybackConfirmed())
	{
		// 外部 Stop 已生效但結果仍排隊時先停止碰撞；不能誤消耗預約，也不能把自然淡出誤判為中斷。
		DeactivateHitbox();
		return;
	}
	RefreshAttackTiming();
	// 越頂落地分開完成後才能確定「仍在對手另一側」與「腳下是擂台」；任一不成立就作廢預約，本招照常收招（ADR-0009）。
	// 仍在空中或自然落下時不判定，窗口只是尚未開。
	if (!CommandBuffer.Attack.IsNone() && RequiresCrossedGate() && bAirborneArcUsed && AirbornePhase == EFightingAirbornePhase::None)
	{
		if (!HasCrossedOpponent()) { ClearCommandBuffer(TEXT("CrossedLost")); }
		else if (!IsStandingOnArenaFloor()) { ClearCommandBuffer(TEXT("NotOnArena")); }
	}
	// Notify 的微小觸發偏移可能略早於實際邊界；沿同一份素材秒數在下一個更新補處理，跨整窗仍拒絕。
	if (IsCommandLinkOpen() && !CommandBuffer.Attack.IsNone()) { ConsumeCommandBuffer(); }
}

bool AFightingCharacter::ResolveAirborneLandingTargets(const FVector& JumperLocation, const FVector& OpponentLocation,
	const FVector& TakeoffLocation, float ContactDistance, FVector& OutPrimary, FVector& OutAlternate)
{
	// 只看水平面：高度差不影響雙方 Capsule 是否在落地後互相卡住。
	const FVector2D Jumper(JumperLocation);
	const FVector2D Other(OpponentLocation);
	const FVector2D Offset = Jumper - Other;
	if (Offset.SizeSquared() >= FMath::Square(static_cast<double>(ContactDistance)))
	{
		OutPrimary = JumperLocation;
		OutAlternate = JumperLocation;
		return false;
	}
	// 離地者中心所在的一側就是重疊較少的一側；恰好重合時沒有「已過中心」可言，退回起跳側。
	FVector2D Side = Offset.GetSafeNormal();
	if (Side.IsNearlyZero())
	{
		Side = (FVector2D(TakeoffLocation) - Other).GetSafeNormal();
	}
	if (Side.IsNearlyZero())
	{
		Side = FVector2D(1.0, 0.0);
	}
	const FVector2D Primary = Other + Side * ContactDistance;
	const FVector2D Alternate = Other - Side * ContactDistance;
	OutPrimary = FVector(Primary.X, Primary.Y, JumperLocation.Z);
	OutAlternate = FVector(Alternate.X, Alternate.Y, JumperLocation.Z);
	return true;
}

float AFightingCharacter::ResolveAirborneLandingScale(float FinalDistance, float OpponentAlong, float OpponentLateral,
	float ContactDistance, float MinScale, float MaxScale)
{
	// 沒有水平距離、或對手橫向已錯開（落點不可能與對手重疊）時不調整。
	if (!(FinalDistance > UE_KINDA_SMALL_NUMBER) || !(ContactDistance > 0.0f) || FMath::Abs(OpponentLateral) >= ContactDistance)
	{
		return 1.0f;
	}
	// 沿起跳面向時，落點距對手投影至少要有 Clearance 才不重疊。
	const float Clearance = FMath::Sqrt(FMath::Square(ContactDistance) - FMath::Square(OpponentLateral));
	if (FMath::Abs(FinalDistance - OpponentAlong) >= Clearance)
	{
		return 1.0f;
	}
	// 預定落點已越過對手投影 → 延伸到對手另一側；還沒越過 → 縮短到對手前方，縮到不到 0 就改取另一側。
	float TargetDistance = FinalDistance >= OpponentAlong ? OpponentAlong + Clearance : OpponentAlong - Clearance;
	if (TargetDistance <= 0.0f)
	{
		TargetDistance = OpponentAlong + Clearance;
	}
	return FMath::Clamp(TargetDistance / FinalDistance, MinScale, MaxScale);
}

float AFightingCharacter::ComputeAirborneLandingScaleTarget() const
{
	const AFightingCharacter* Other = GetOpponent();
	if (!IsValid(Other) || AirborneDirection.IsNearlyZero())
	{
		return 1.0f;
	}
	const FVector2D Direction(AirborneDirection.GetSafeNormal2D());
	const FVector2D Relative = FVector2D(Other->GetActorLocation()) - FVector2D(AirborneTakeoff);
	const float Along = static_cast<float>(FVector2D::DotProduct(Relative, Direction));
	const float Lateral = static_cast<float>(FVector2D::CrossProduct(Direction, Relative));
	const float ContactDistance = GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ Other->GetCapsuleComponent()->GetScaledCapsuleRadius() + AirborneLandingMarginCm;
	return ResolveAirborneLandingScale(static_cast<float>(AttackTiming.AirborneArcAt(1.0f).X), Along, Lateral,
		ContactDistance, AirborneLandingMinScale, AirborneLandingMaxScale);
}

void AFightingCharacter::UpdateAirborneArc()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	// 1. 空中被中斷後由重力落下；站穩才分開，避免在半空把角色橫向瞬移。
	if (AirbornePhase == EFightingAirbornePhase::Falling)
	{
		if (Movement->IsMovingOnGround()) { LandAirborneArc(); }
		return;
	}
	// 2. 只看本次攻擊有沒有離地段（Airborne Arc），不看它打不打人（ADR-0008）；攻擊已消失而仍在推進時改為落下。
	const bool bOwnArc = IsAttacking() && !bAttackInterrupted && AttackTiming.HasAirborne() && IsAttackPlaybackConfirmed();
	if (!bOwnArc)
	{
		if (AirbornePhase == EFightingAirbornePhase::Driven) { AbortAirborneArcDrive(TEXT("attack lost")); }
		return;
	}
	// 3. 進度一律取自素材位置（含邊界容差），與 Startup／Recovery 的分界使用同一時間來源（ADR-0004）。
	const float At = FFightingAttackTiming::Reached(GetAttackPosition());
	if (AirbornePhase == EFightingAirbornePhase::None)
	{
		// 長幀一次跨過整段離地時不補跳；本招照常收尾，只是沒有位移。
		if (bAirborneArcUsed || At < AttackTiming.AirborneBegin || At >= AttackTiming.AirborneEnd) { return; }
		BeginAirborneArc();
	}
	const float Alpha = FMath::Clamp((At - AttackTiming.AirborneBegin) / (AttackTiming.AirborneEnd - AttackTiming.AirborneBegin), 0.0f, 1.0f);
	// 4. 依實際位置掃掠（ADR-0007）：先水平、後垂直。牆的高度決定擋不擋得住，跳得夠高就越過矮牆；對手 Pawn 不參與。
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AirborneArcSweep), false, this);
	if (AFightingCharacter* Other = GetOpponent()) { Params.AddIgnoredActor(Other); }
	const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
	const auto Sweep = [this, Capsule, &Params, &Responses](const FVector& From, const FVector& To, FHitResult& OutHit)
	{
		return GetWorld()->SweepSingleByChannel(OutHit, From, To, Capsule->GetComponentQuat(),
			Capsule->GetCollisionObjectType(), Capsule->GetCollisionShape(), Params, Responses);
	};
	const FVector Current = GetActorLocation();
	FVector Reached = Current;
	// 4a. 水平：撞牆後整段停在擋住處（高度照軌跡走完），不沿牆滑動，也不在之後的幀重新前進。
	if (!bAirborneHorizontalBlocked)
	{
		const FVector Lift(0.0, 0.0, AirborneSweepLiftCm);
		// 預判落點（landing-prediction）：依對手目前位置調整整段水平距離，讓落點本身不與對手重疊，不靠落地瞬移分開。
		// 縮放以固定速率追上目標，對手在空中期間移動時平順跟隨。
		const float TargetScale = ComputeAirborneLandingScaleTarget();
		AirborneLandingScale = FMath::FInterpConstantTo(AirborneLandingScale, TargetScale, GetWorld()->GetDeltaSeconds(), AirborneLandingScaleRatePerSecond);
		if (FMath::Abs(AirborneLandingScale - AirborneLoggedLandingScale) >= AirborneLandingScaleLogStep)
		{
			AirborneLoggedLandingScale = AirborneLandingScale;
			UE_LOG(LogTndaFighter, Verbose, TEXT("AirborneArc landing prediction: actor=%s scale=%.2f target=%.2f"), *GetName(), AirborneLandingScale, TargetScale);
		}
		// 距離、高度與曲線形狀取自起招時快照的標記參數，各招在 Montage Editor 各自調整；進行中的攻擊不受資產後續修改影響。
		const FVector Desired = AirborneTakeoff + AirborneDirection * (AttackTiming.AirborneArcAt(Alpha).X * AirborneLandingScale);
		const FVector Target(Desired.X, Desired.Y, Current.Z);
		FHitResult Hit;
		if (Sweep(Current + Lift, Target + Lift, Hit))
		{
			bAirborneHorizontalBlocked = true;
			// 起點就卡在阻擋物中時不前進，避免沿穿透方向被推出牆外。
			Reached = Hit.bStartPenetrating ? Current : Hit.Location - Lift;
			UE_LOG(LogTndaFighter, Verbose, TEXT("AirborneArc blocked: actor=%s location=%s by=%s"),
				*GetName(), *Reached.ToCompactString(), *GetNameSafe(Hit.GetActor()));
		}
		else
		{
			Reached = Target;
		}
	}
	// 4b. 垂直：依軌跡高度（Airborne Arc 的高度曲線，留空為拋物線）移動；下降途中碰到可站立的面（例如牆頂）就在那裡著地，不穿進牆體。
	const double Height = AttackTiming.AirborneArcAt(Alpha).Y;
	const FVector VerticalTarget(Reached.X, Reached.Y, AirborneTakeoff.Z + Height);
	FHitResult VerticalHit;
	const bool bVerticalHit = Sweep(Reached, VerticalTarget, VerticalHit);
	const bool bDescending = VerticalTarget.Z < Reached.Z;
	// 水平掃掠抬高 5 cm，放回原高度後 Capsule 底部可能剛好壓進牆頂（重疊不到 5 cm）。起點重疊且分離方向朝上時，
	// 下降中就是踩在那個面上：推出重疊並在該處落地，不做無掃掠放置，避免沉進牆體。
	// 水平已撞牆（貼著牆面或牆角）與分離方向水平的重疊都不影響上下移動，照軌跡高度放置。
	if (bVerticalHit && VerticalHit.bStartPenetrating)
	{
		if (!bAirborneHorizontalBlocked && bDescending && VerticalHit.Normal.Z >= Movement->GetWalkableFloorZ())
		{
			SetActorLocation(Reached + VerticalHit.Normal * (VerticalHit.PenetrationDepth + UE_KINDA_SMALL_NUMBER), false, nullptr, ETeleportType::None);
			LandAirborneArc();
			return;
		}
		SetActorLocation(VerticalTarget, false, nullptr, ETeleportType::None);
	}
	else
	{
		SetActorLocation(bVerticalHit ? VerticalHit.Location : VerticalTarget, false, nullptr, ETeleportType::None);
	}
	if (bVerticalHit && !VerticalHit.bStartPenetrating && bDescending && Movement->IsWalkable(VerticalHit))
	{
		LandAirborneArc();
		return;
	}
	if (At < AttackTiming.AirborneEnd) { return; }
	// 5. 落地時段結束：腳下有可站立地面（含外層高台這種小落差，Walking 會貼齊）才直接落地，否則交給重力落下、站穩才落地。
	FFindFloorResult Floor;
	Movement->FindFloor(GetActorLocation(), Floor, false);
	if (Floor.IsWalkableFloor())
	{
		LandAirborneArc();
	}
	else
	{
		AbortAirborneArcDrive(TEXT("no floor at airborne end"));
	}
}

void AFightingCharacter::BeginAirborneArc()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	AirborneTakeoff = GetActorLocation();
	bAirborneHorizontalBlocked = false;
	// 攻擊期間面向已凍結，Actor 前方就是出招當下的面向；軌跡不再追蹤對手。
	AirborneDirection = GetActorForwardVector().GetSafeNormal2D();
	// 越過必須是「從對手上方通過」：起跳時對手不在前方（面向仍在轉、背對起跳）的跳躍從第一幀就對手在後方，不能算越過。
	bAirborneOpponentAhead = bHasValidOpponentDirection && FVector::DotProduct(AirborneDirection, LastValidOpponentDirection.GetSafeNormal2D()) > 0.0f;
	// 起跳當下直接採用預判縮放（此時水平位移為 0，不會跳動），之後每幀平順追上目標。
	AirborneLandingScale = AirborneLoggedLandingScale = ComputeAirborneLandingScaleTarget();
	// 單方改成 Ignore 就足夠：Pawn 之間的阻擋取雙方回應的較小值，對手行走或出招也不會撞到本角色。
	AirborneSavedPawnResponse = Capsule->GetCollisionResponseToChannel(ECC_Pawn);
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	// Flying 沒有重力；程式每幀直接放置位置，Montage 的根位移已在素材清為零。
	Movement->StopMovementImmediately();
	Movement->SetMovementMode(MOVE_Flying);
	AirbornePhase = EFightingAirbornePhase::Driven;
	bAirborneArcUsed = true;
	bLandingFeedbackPending = true;
	UE_LOG(LogTndaFighter, Verbose, TEXT("AirborneArc takeoff: actor=%s location=%s direction=%s scale=%.2f"),
		*GetName(), *AirborneTakeoff.ToCompactString(), *AirborneDirection.ToCompactString(), AirborneLandingScale);
}

void AFightingCharacter::AbortAirborneArcDrive(const TCHAR* Reason)
{
	// 保留目前高度，只取消水平推進；互擋維持暫停，站穩後才與對手分開。
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->StopMovementImmediately();
	Movement->SetMovementMode(MOVE_Falling);
	AirbornePhase = EFightingAirbornePhase::Falling;
	UE_LOG(LogTndaFighter, Verbose, TEXT("AirborneArc falling: actor=%s location=%s reason=%s"), *GetName(), *GetActorLocation().ToCompactString(), Reason);
}

void AFightingCharacter::LandAirborneArc()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	// 1. 程式推進中落地（軌跡走完或下降途中踩到可站立的面）時交回地面移動，Walking 會貼齊腳下地面；
	//    自然落下的情況已由 CharacterMovement 站穩。高度不再強制回到起跳基準，落點可以比起跳點低或高。
	if (AirbornePhase == EFightingAirbornePhase::Driven)
	{
		Movement->StopMovementImmediately();
		Movement->SetMovementMode(MOVE_Walking);
	}
	// 2. 預判落點正常時不會重疊；以下分開只是保險（牆擋住、對手空中突然移動、縮放被上下限夾住）。
	//    互擋恢復前先分開：優先推到目前所在的一側，被牆擋住才改推對手另一側；兩側都擋住時交給碰撞自行解開。
	FVector Primary;
	FVector Alternate;
	const AFightingCharacter* Other = GetOpponent();
	const float ContactDistance = IsValid(Other)
		? Capsule->GetScaledCapsuleRadius() + Other->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.0f;
	bool bSeparated = true;
	bool bPushed = false;
	if (IsValid(Other) && ResolveAirborneLandingTargets(GetActorLocation(), Other->GetActorLocation(), AirborneTakeoff, ContactDistance, Primary, Alternate))
	{
		bPushed = true;
		const auto TryMoveTo = [this](const FVector& Target)
		{
			SetActorLocation(Target, true, nullptr, ETeleportType::None);
			return FVector::Dist2D(GetActorLocation(), Target) <= AirborneLandingToleranceCm;
		};
		bSeparated = TryMoveTo(Primary) || TryMoveTo(Alternate);
		// 切回 Walking 時算的地板是分開前的位置；分開後同一 Tick 就會判「腳下是不是擂台」（越頂接招、出界），要以分開後的位置重算。
		Movement->FindFloor(GetActorLocation(), Movement->CurrentFloor, false);
	}
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, AirborneSavedPawnResponse);
	AirbornePhase = EFightingAirbornePhase::None;
	FFindFloorResult LandingFloor;
	Movement->FindFloor(GetActorLocation(), LandingFloor, false);
	PublishLandingFeedback(LandingFloor);
	// pushed=1 代表落地時仍重疊、用了保險分開；預判正常時應為 0。
	UE_LOG(LogTndaFighter, Verbose, TEXT("AirborneArc landed: actor=%s location=%s separated=%d pushed=%d scale=%.2f"),
		*GetName(), *GetActorLocation().ToCompactString(), bSeparated, bPushed, AirborneLandingScale);
}

void AFightingCharacter::UpdateReaction()
{
	if (ReactionInstanceId == INDEX_NONE)
	{
		return;
	}
	UAnimInstance* AnimInstance = ReactionAnimInstance.Get();
	if (!IsValid(GetMesh()) || !IsValid(AnimInstance) || GetMesh()->GetAnimInstance() != AnimInstance
		|| AnimInstance->GetMontageInstanceForID(ReactionInstanceId) == nullptr)
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Reaction cleanup: actor=%s montage=%s instance=%d reason=playback owner or instance lost"),
		*GetName(), *GetNameSafe(ActiveReactionMontage.Get()), ReactionInstanceId);
		// 只釋放播放；硬直仍由計時器解除，播放者遺失不會造成永久鎖定，也不提前解鎖。
		ReleaseReactionPlayback(true);
	}
}

void AFightingCharacter::ClearAttackMovementIntent()
{
	// 共同移動已清除；衍生類別只需移除自身保存的推擠意圖。
}

void AFightingCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndHitPush();
	bLandingFeedbackPending = false;
	bLandingPlaybackPending = false;
	++LandingFeedbackSerial;
	ClearCombatFeedback();
	// 趁 Mesh／AnimInstance 尚可存取時，先解除 World 回呼、使攻擊回呼失效並清理播放，再交給父類結束角色生命週期。
	if (GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.IsBoundToObject(this))
	{
		GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.Unbind();
	}
	if (WorldPostActorTickHandle.IsValid())
	{
		FWorldDelegates::OnWorldPostActorTick.Remove(WorldPostActorTickHandle);
		WorldPostActorTickHandle.Reset();
	}
	if (RootTransformUpdatedHandle.IsValid())
	{
		GetCapsuleComponent()->TransformUpdated.Remove(RootTransformUpdatedHandle);
		RootTransformUpdatedHandle.Reset();
	}
	// 硬直計時器隨角色生命週期清除，反覆 PIE 與換圖不留下舊回呼。
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StunTimer);
	}
	FinishAttack(true);
	ReleaseReactionPlayback(true);
	Super::EndPlay(EndPlayReason);
}

void AFightingCharacter::RefreshOpponentDirection()
{
	// 即使攻擊或離地暫停自動轉身，仍更新目標方向；恢復地面資格後才能追向最新位置。
	const AFightingCharacter* CurrentOpponent = Opponent.Get();
	if (!IsValid(CurrentOpponent))
	{
		return;
	}

	bHasValidOpponentDirection = UpdateHorizontalOpponentDirection(
		GetActorLocation(),
		CurrentOpponent->GetActorLocation(),
		LastValidOpponentDirection);
	if (bHasValidOpponentDirection)
	{
		DesiredFacingYaw = LastValidOpponentDirection.Rotation().Yaw;
		bHasDesiredFacingYaw = true;
	}
}

void AFightingCharacter::SnapFacingToOpponent(const TCHAR* Reason)
{
	// 以當下雙方位置計算（不用 DesiredFacingYaw：它在本 Tick 稍後才更新）；只改 Yaw，保留 Pitch／Roll。
	FVector Direction;
	if (!TryGetCurrentOpponentDirection(Direction)) { return; }
	const FRotator Current = GetActorRotation();
	const float Yaw = Direction.Rotation().Yaw;
	SetActorRotation(FRotator(Current.Pitch, Yaw, Current.Roll));
	UE_LOG(LogTndaFighter, Log, TEXT("Facing snap: actor=%s reason=%s yaw=%.1f from=%.1f"), *GetName(), Reason, Yaw, Current.Yaw);
}

void AFightingCharacter::UpdateFacing(float DeltaSeconds)
{
	// 1. 有效方向只是目標，還須通過一般地面資格才可寫 Actor Rotation，避免搶走特殊動作的旋轉控制；
	// KnockedOut／Victory 依規格持續自動面向（結束 Montage 停在末幀、不再有其他動作），只要求仍落地。
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const bool bEndedOnGround = IsCombatStateEnded(CombatState) && IsValid(Movement) && Movement->IsMovingOnGround();
	if (!Opponent.IsValid() || !bHasDesiredFacingYaw || !(IsInNormalGroundState() || bEndedOnGround))
	{
		return;
	}

	// 2. 只替換 Yaw，保留當前 Pitch／Roll；首次有效面向或插值速度為零時立即對正，之後才平滑追向。
	// 這也讓 SetOpponent 在 DeltaSeconds=0 的出生初始化能先完成正確朝向。
	const FRotator CurrentRotation = GetActorRotation();
	const FRotator TargetRotation(CurrentRotation.Pitch, DesiredFacingYaw, CurrentRotation.Roll);
	const bool bShouldSnap = !bHasAppliedFacing || FacingInterpolationSpeed <= 0.0f;
	const FRotator NewRotation = bShouldSnap
		? TargetRotation
		: FMath::RInterpTo(CurrentRotation, TargetRotation, DeltaSeconds, FacingInterpolationSpeed);
	SetActorRotation(NewRotation);
	bHasAppliedFacing = true;
}
