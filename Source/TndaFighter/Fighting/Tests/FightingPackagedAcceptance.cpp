// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if !UE_BUILD_SHIPPING

#include "Fighting/FightingPlayerCharacter.h"
#include "Fighting/FightingCpuController.h"

#include "Fighting/FightingHealthComponent.h"
#include "TndaFighter.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Fighting/FightingDamageNotifyState.h"

namespace FightingPackagedAcceptance
{
	/** 只由 Development 打包版的顯式命令列啟動；不改一般遊戲及 Shipping 行為。 */
	struct FScenario
	{
		/** 命令列案例名稱，回報時用來與封裝腳本逐項對應。 */
		FString Name;
		/** 正式選招入口的語意輸入。 */
		FName Command;
		/** 踢頭需提供方向 6，其餘案例保持中立。 */
		TArray<int32> Directions;
		/** 正式角色之間的起始 Y 軸距離，踢頭案例採不同站位。 */
		float Distance = 100.0f;
		/** CPU 自正式攻擊開始後本案例應被扣除的生命值。 */
		int32 ExpectedDamage = 10;
		/** 1P 自正式攻擊開始後本案例應被扣除的生命值。 */
		int32 ExpectedPlayerDamage = 0;
		/** 正式攻擊開始前的 CPU HP，讓測試可建立已歸零的前置狀態。 */
		int32 CpuHealthBeforeAttack = 100;
		/** 正式攻擊開始前的 1P HP。 */
		int32 PlayerHealthBeforeAttack = 100;
		/** 首次攻擊後注入 wall-clock 停頓的遊戲時間點；負值代表正常幀。 */
		double HitchAt = 0.30;
		/** 停頓秒數；500 ms 案例仍以引擎實際遊戲 Delta 判斷。 */
		float HitchSeconds = 0.18f;
		/** 取消與一般 hitch 的互斥案例開關。 */
		bool bCancel = false;
		/** 500 ms 案例要求單一實際更新跨過整段 Damage Active。 */
		bool bRequireWholeActiveJump = false;
		/** 記錄首次長幀後端點，避免後續幀偽裝成完整跨越。 */
		bool bCheckedFirstPostHitch = false;
		/** 從正式 Montage Notify 讀出的當次 Active 區間。 */
		float ActiveStart = 0.0f;
		/** 同一段 Damage Notify 的結束秒數。 */
		float ActiveEnd = 0.0f;
		/** 起始進度在 Active 前、下一個真實動畫進度在 Active 後。 */
		bool bWholeActiveJump = false;
		/** 停頓已注入，後續 World Delta 才納入斷言。 */
		bool bHitchDone = false;
		/** 已送出一次取消，避免測試自己延長淡出。 */
		bool bCancelDone = false;
		/** 本案例在攻擊前以 `CPUDefense on` 固定 CPU 防禦覆寫。 */
		bool bCpuDefenseForced = false;
		/** CPU 曾在本案例有效時間內播放正式防禦 Montage。 */
		bool bObservedDefenseMontage = false;
		/** 本案例要求 CPU 實際扣血後播放正式挨打 Montage。 */
		bool bExpectHitReaction = false;
		/** CPU 曾在本案例有效時間內播放正式挨打 Montage。 */
		bool bObservedHitReactionMontage = false;
		/** 本案例改由 CPU 主動攻擊 1P，驗證受擊處理沒有陣營差異。 */
		bool bCpuAttacks = false;
		/** 本案例同時由雙方出招，驗證 CPU 防禦不撤銷已收集的 CPU 命中。 */
		bool bMutualAttacks = false;
		/** 攻擊前依序開啟、關閉防禦，驗證關閉只影響後續命中。 */
		bool bToggleGuardOffBeforeAttack = false;
		/** 防禦動畫開始後才關閉開關，驗證不會截斷已開始的反應。 */
		bool bToggleGuardOffDuringReaction = false;
		/** 已在防禦反應期間送出關閉指令。 */
		bool bGuardOffIssuedDuringReaction = false;
		/** 關閉指令後正式防禦 Montage 仍在播放。 */
		bool bDefenseContinuedAfterGuardOff = false;
		/** 受擊反應期間已檢查過指令是否仍受鎖定。 */
		bool bCheckedReactionLock = false;
		/** 反應鎖定期間發出的攻擊指令確實被拒絕。 */
		bool bReactionRejectedCommand = false;
		/** 攻擊前先將 CPU HP 歸零，用於驗證無實際扣血不播挨打。 */
		bool bStartCpuDepleted = false;
		/** 攻擊前移除 CPU 的反應 Montage 參照，用於驗證播放失敗不回滾扣血。 */
		bool bForceHitReactionPlaybackFailure = false;
		/** 不應播放挨打時，若觀測到正式 Montage 即為失敗。 */
		bool bExpectNoHitReaction = false;
		/** 本案例需要在 CPU 還在受擊時送出第二次有效攻擊。 */
		bool bRequireReactionRestart = false;
		/** 第二次攻擊已在第一段受擊反應仍播放時成功開始。 */
		bool bSecondReactionAttackStarted = false;
		/** 第一擊已在命中成立後取消，使同一攻擊者能於受擊鎖定中送出獨立第二擊。 */
		bool bFirstReactionAttackCancelled = false;
		/** 第二次命中使 `AM_Hitted` 播放進度回到開頭，證明反應重新開始。 */
		bool bObservedReactionRestart = false;
		/** 第二次攻擊前觀測到的挨打 Montage 最高進度。 */
		float MaxReactionPositionBeforeRestart = 0.0f;
		/** 取消後已送出下一次正式攻擊。 */
		bool bSecondAttack = false;
		/** 取消呼叫當下攻擊鎖仍存在。 */
		bool bObservedCancelLock = false;
		/** 0 等待角色、1 穩定站位、2 執行正式攻擊與斷言。 */
		int32 Stage = 0;
		/** 只在真實 Game World Tick 計數，拒絕只執行純規則測試。 */
		int32 WorldTicks = 0;
		/** 停頓後實際世界 Delta，不以 wall-clock 推測。 */
		float MaxWorldDelta = 0.0f;
		/** 正式 AnimInstance 播放進度的最大觀測值。 */
		float MaxMontagePosition = 0.0f;
		/** 長幀前的正式動畫進度。 */
		float PositionBeforeHitch = 0.0f;
		/** 長幀後正式動畫已繼續推進。 */
		bool bMontageAdvancedAfterHitch = false;
		/** 以 wall-clock 控制測試逾時，避免遊戲暫停時永遠等不到 World 時間。 */
		double StartedWall = 0.0;
		/** 當前測試階段起始遊戲時間。 */
		float StageStartedWorld = 0.0f;
		/** PIE／Game World 銷毀時不保留角色強參照。 */
		TWeakObjectPtr<AFightingPlayerCharacter> Player;
		/** 測試對手，無效時以失敗而非讀取已銷毀物件。 */
		TWeakObjectPtr<AFightingCharacter> Cpu;
	};

	/** 僅在本次程序命令列案例存在時建立。 */
	static TOptional<FScenario> Scenario;
	/** 模組卸載時解除 World 回呼，不留下跨 session 的靜態 delegate。 */
	static FDelegateHandle TickHandle;

	/** 以可機讀 Log 回報真實扣血斷言並請求進程結束，供外部封裝腳本解析。 */
	static void Finish(bool bPassed, const TCHAR* Reason)
	{
		const FScenario& Test = Scenario.GetValue();
		UE_LOG(LogTndaFighter, Display,
			TEXT("HITBOX_ACCEPTANCE result=%s scenario=%s reason=%s ticks=%d max_delta=%.4f max_montage=%.4f"),
			bPassed ? TEXT("PASS") : TEXT("FAIL"), *Test.Name, Reason,
			Test.WorldTicks, Test.MaxWorldDelta, Test.MaxMontagePosition);
		UE_LOG(LogTndaFighter, Display, TEXT("TEST COMPLETE. EXIT CODE: %d"), bPassed ? 0 : 1);
		FPlatformMisc::RequestExit(false);
	}

	/** 每個正式 Game World Tick 推進測試；Editor World 不得成為打包驗收證據。 */
	static void Tick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
	{
		if (!Scenario || !World || World->WorldType != EWorldType::Game || TickType != LEVELTICK_All)
		{
			return;
		}
		FScenario& Test = Scenario.GetValue();
		if (FPlatformTime::Seconds() - Test.StartedWall > 25.0)
		{
			Finish(false, TEXT("timeout"));
			return;
		}
		++Test.WorldTicks;
		if (Test.bHitchDone)
		{
			Test.MaxWorldDelta = FMath::Max(Test.MaxWorldDelta, DeltaSeconds);
		}
		if (Test.Stage == 0)
		{
			AFightingPlayerCharacter* Player = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
			AFightingCharacter* Cpu = Player ? Player->GetOpponent() : nullptr;
			if (!IsValid(Player) || !IsValid(Cpu))
			{
				return;
			}
			Test.Player = Player;
			Test.Cpu = Cpu;
			// 既有命中驗收要求靜止靶；正式遊戲仍預設自主 AI，只對本次 fixture 關閉。
			if (AFightingCpuController* Controller = Cast<AFightingCpuController>(Cpu->GetController()))
			{
				Controller->SetAIEnabled(false);
			}
			Player->SetActorLocation(FVector(1800.0, 1663.0, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
			Cpu->SetActorLocation(FVector(1800.0, 1663.0 + Test.Distance, 302.15), false, nullptr, ETeleportType::TeleportPhysics);
			Player->GetCharacterMovement()->StopMovementImmediately();
			Cpu->GetCharacterMovement()->StopMovementImmediately();
			Test.StageStartedWorld = World->GetTimeSeconds();
			Test.Stage = 1;
			return;
		}
		AFightingPlayerCharacter* Player = Test.Player.Get();
		AFightingCharacter* Cpu = Test.Cpu.Get();
		if (!IsValid(Player) || !IsValid(Cpu))
		{
			Finish(false, TEXT("fighter-invalid"));
			return;
		}
		const float Now = World->GetTimeSeconds();
		if (Test.Stage == 1)
		{
			if (Now - Test.StageStartedWorld < 0.4f)
			{
				return;
			}
			if (Test.bCpuDefenseForced || Test.bToggleGuardOffBeforeAttack)
			{
				GEngine->Exec(World, TEXT("tnda.Debug.CPUDefense on"));
			}
			if (Test.bToggleGuardOffBeforeAttack)
			{
				GEngine->Exec(World, TEXT("tnda.Debug.CPUDefense auto"));
				const UAnimMontage* DefenseMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Def.AM_Def"));
				if (UAnimInstance* CpuAnim = Cpu->GetMesh()->GetAnimInstance(); IsValid(DefenseMontage) && CpuAnim && CpuAnim->Montage_IsPlaying(DefenseMontage))
				{
					Finish(false, TEXT("guard-toggle-played-animation"));
					return;
				}
			}
			if (Test.bStartCpuDepleted)
			{
				const int32 Deducted = Cpu->GetHealthComponent()->ApplyDamage(100);
				if (Deducted != 100 || Cpu->GetHealthComponent()->CurrentHealth != 0)
				{
					Finish(false, TEXT("cpu-deplete-setup"));
					return;
				}
			}
			if (Test.bForceHitReactionPlaybackFailure)
			{
				Cpu->OverrideReactionMontagesForAcceptance(nullptr, nullptr);
			}
			Test.CpuHealthBeforeAttack = Cpu->GetHealthComponent()->CurrentHealth;
			Test.PlayerHealthBeforeAttack = Player->GetHealthComponent()->CurrentHealth;
			AFightingCharacter* Attacker = Test.bCpuAttacks
				? static_cast<AFightingCharacter*>(Cpu)
				: static_cast<AFightingCharacter*>(Player);
			if (!Attacker->TryExecuteCommand(Test.Command, Test.Directions))
			{
				Finish(false, TEXT("attack-rejected"));
				return;
			}
			if (Test.bMutualAttacks && !Player->TryExecuteCommand(Test.Command, Test.Directions))
			{
				Finish(false, TEXT("mutual-player-attack-rejected"));
				return;
			}
			if (Test.bRequireWholeActiveJump)
			{
				UAnimMontage* Montage = Player->CurrentAttack.Montage.Get();
				if (!IsValid(Montage))
				{
					Finish(false, TEXT("montage-missing"));
					return;
				}
				for (const FAnimNotifyEvent& Notify : Montage->Notifies)
				{
					if (IsValid(Notify.NotifyStateClass) && Notify.NotifyStateClass->IsA<UFightingDamageNotifyState>())
					{
						Test.ActiveStart = Notify.GetTriggerTime();
						Test.ActiveEnd = Notify.GetEndTriggerTime();
						break;
					}
				}
				if (Test.ActiveEnd <= Test.ActiveStart)
				{
					Finish(false, TEXT("active-missing"));
					return;
				}
			}
			Test.StageStartedWorld = Now;
			Test.Stage = 2;
			return;
		}
		if (Test.Stage == 2)
		{
			AFightingCharacter* Attacker = Test.bCpuAttacks
				? static_cast<AFightingCharacter*>(Cpu)
				: static_cast<AFightingCharacter*>(Player);
			AFightingCharacter* ReactionTarget = Test.bCpuAttacks
				? static_cast<AFightingCharacter*>(Player)
				: Cpu;
			if (Test.bCpuDefenseForced)
			{
				const UAnimMontage* DefenseMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Def.AM_Def"));
				if (UAnimInstance* CpuAnim = Cpu->GetMesh()->GetAnimInstance())
				{
					Test.bObservedDefenseMontage |= IsValid(DefenseMontage) && CpuAnim->Montage_IsPlaying(DefenseMontage);
					if (Test.bToggleGuardOffDuringReaction && Test.bObservedDefenseMontage && !Test.bGuardOffIssuedDuringReaction)
					{
						GEngine->Exec(World, TEXT("tnda.Debug.CPUDefense auto"));
						Test.bGuardOffIssuedDuringReaction = true;
						Test.bDefenseContinuedAfterGuardOff = IsValid(DefenseMontage) && CpuAnim->Montage_IsPlaying(DefenseMontage);
					}
				}
			}
			if (Test.bExpectHitReaction)
			{
				const UAnimMontage* HitMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Hitted.AM_Hitted"));
				if (UAnimInstance* TargetAnim = ReactionTarget->GetMesh()->GetAnimInstance())
				{
					const bool bReactionPlaying = IsValid(HitMontage) && TargetAnim->Montage_IsPlaying(HitMontage);
					Test.bObservedHitReactionMontage |= bReactionPlaying;
					if (bReactionPlaying && !Test.bCheckedReactionLock)
					{
						Test.bCheckedReactionLock = true;
						Test.bReactionRejectedCommand = !ReactionTarget->TryExecuteCommand(FName(TEXT("X")), {});
					}
					if (Test.bRequireReactionRestart && !Test.bSecondReactionAttackStarted)
					{
						Test.MaxReactionPositionBeforeRestart = FMath::Max(Test.MaxReactionPositionBeforeRestart,
							TargetAnim->Montage_GetPosition(HitMontage));
						if (bReactionPlaying && !Test.bFirstReactionAttackCancelled)
						{
							Player->CancelAttack();
							Test.bFirstReactionAttackCancelled = true;
						}
						else if (bReactionPlaying && !Player->IsAttacking())
						{
							Test.bSecondReactionAttackStarted = Player->TryExecuteCommand(Test.Command, Test.Directions);
						}
					}
					else if (Test.bRequireReactionRestart && Test.bSecondReactionAttackStarted && bReactionPlaying)
					{
						Test.bObservedReactionRestart |= TargetAnim->Montage_GetPosition(HitMontage)
							+ 0.10f < Test.MaxReactionPositionBeforeRestart;
					}
				}
			}
			if (Test.bExpectNoHitReaction)
			{
				const UAnimMontage* HitMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Hitted.AM_Hitted"));
				if (UAnimInstance* CpuAnim = Cpu->GetMesh()->GetAnimInstance(); IsValid(HitMontage) && CpuAnim && CpuAnim->Montage_IsPlaying(HitMontage))
				{
					Finish(false, TEXT("unexpected-hit-reaction"));
					return;
				}
			}
			if (UAnimInstance* Anim = Attacker->GetMesh()->GetAnimInstance())
			{
				if (UAnimMontage* Montage = Attacker->CurrentAttack.Montage.Get())
				{
					const float MontagePosition = Anim->Montage_GetPosition(Montage);
					Test.MaxMontagePosition = FMath::Max(Test.MaxMontagePosition, MontagePosition);
					if (Test.bHitchDone && MontagePosition > Test.PositionBeforeHitch + 0.10f)
					{
						Test.bMontageAdvancedAfterHitch = true;
					}
					if (Test.bRequireWholeActiveJump && Test.bHitchDone && !Test.bCheckedFirstPostHitch)
					{
						Test.bWholeActiveJump = Test.PositionBeforeHitch < Test.ActiveStart
							&& MontagePosition > Test.ActiveEnd;
						Test.bCheckedFirstPostHitch = true;
					}
				}
			}
			const float Elapsed = Now - Test.StageStartedWorld;
			if (Test.bCancel && !Test.bCancelDone && Elapsed >= 0.20f)
			{
				Player->CancelAttack();
				Test.bObservedCancelLock = Player->IsAttacking();
				Test.bCancelDone = true;
			}
			if (!Test.bCancel && Test.HitchAt >= 0.0 && !Test.bHitchDone && Elapsed >= Test.HitchAt)
			{
				Test.PositionBeforeHitch = Test.MaxMontagePosition;
				Test.bHitchDone = true;
				FPlatformProcess::Sleep(Test.HitchSeconds);
			}
			if (Elapsed < 1.6f)
			{
				return;
			}
			if (Test.bCancel && !Test.bSecondAttack)
			{
				if (Cpu->GetHealthComponent()->CurrentHealth != 100 || !Test.bObservedCancelLock || Player->IsAttacking())
				{
					Finish(false, TEXT("cancel-cutoff-or-lock"));
					return;
				}
				if (!Player->TryExecuteCommand(FName(TEXT("X")), {}))
				{
					Finish(false, TEXT("next-attack-rejected"));
					return;
				}
				Test.bSecondAttack = true;
				Test.StageStartedWorld = Now;
				return;
			}
			const int32 CpuDamage = Test.CpuHealthBeforeAttack - Cpu->GetHealthComponent()->CurrentHealth;
			const int32 PlayerDamage = Test.PlayerHealthBeforeAttack - Player->GetHealthComponent()->CurrentHealth;
			const bool bDamageMatches = CpuDamage == Test.ExpectedDamage
				&& PlayerDamage == Test.ExpectedPlayerDamage;
			const bool bAdvanced = Test.WorldTicks >= 10 && Test.MaxMontagePosition > 0.35f;
			const bool bHitchAdvanced = Test.bCancel || Test.HitchAt < 0.0
				|| (Test.bHitchDone && Test.MaxWorldDelta >= (Test.bRequireWholeActiveJump ? 0.35f : 0.17f)
					&& Test.bMontageAdvancedAfterHitch);
			const bool bActiveCrossed = !Test.bRequireWholeActiveJump || Test.bWholeActiveJump;
			const bool bDefensePlayed = !Test.bCpuDefenseForced || Test.bObservedDefenseMontage;
			const bool bDefenseSurvivedGuardOff = !Test.bToggleGuardOffDuringReaction
				|| (Test.bGuardOffIssuedDuringReaction && Test.bDefenseContinuedAfterGuardOff);
			const bool bHitReactionPlayed = !Test.bExpectHitReaction || Test.bObservedHitReactionMontage;
			const bool bReactionLocked = !Test.bExpectHitReaction
				|| (Test.bCheckedReactionLock && Test.bReactionRejectedCommand);
			const bool bReactionRestarted = !Test.bRequireReactionRestart
				|| (Test.bSecondReactionAttackStarted && Test.bObservedReactionRestart);
			Finish(bDamageMatches && bAdvanced && bHitchAdvanced && bActiveCrossed && bDefensePlayed && bDefenseSurvivedGuardOff && bHitReactionPlayed && bReactionLocked && bReactionRestarted,
				!bDamageMatches ? TEXT("damage") : !bAdvanced ? TEXT("animation-not-advanced")
				: !bHitchAdvanced ? TEXT("hitch-not-advanced") : !bActiveCrossed ? TEXT("active-not-crossed")
				: !bDefensePlayed ? TEXT("defense-montage-not-observed")
				: !bDefenseSurvivedGuardOff ? TEXT("guard-off-interrupted-defense")
				: !bHitReactionPlayed ? TEXT("hit-montage-not-observed")
				: !bReactionLocked ? TEXT("reaction-command-not-locked")
				: !bReactionRestarted ? TEXT("reaction-not-restarted") : TEXT("ok"));
		}
	}

	/** 只在顯式指定合法場景時訂閱 World Tick；一般遊戲不建立測試狀態。 */
	void Register()
	{
		FString Name;
		if (!FParse::Value(FCommandLine::Get(), TEXT("TndaHitboxScenario="), Name))
		{
			return;
		}
		FScenario Test;
		Test.Name = Name;
		Test.StartedWall = FPlatformTime::Seconds();
		if (Name == TEXT("right") || Name == TEXT("right-normal") || Name == TEXT("right-long")
			|| Name == TEXT("right-miss") || Name == TEXT("cancel"))
		{
			Test.Command = FName(TEXT("X"));
			Test.bCancel = Name == TEXT("cancel");
			Test.bRequireWholeActiveJump = Name == TEXT("right-long");
		}
		else if (Name == TEXT("kick") || Name == TEXT("kick-miss"))
		{
			Test.Command = FName(TEXT("X"));
			Test.Directions.Add(6);
			Test.Distance = 120.0f;
			Test.ExpectedDamage = 15;
		}
		else if (Name == TEXT("left") || Name == TEXT("left-miss"))
		{
			Test.Command = FName(TEXT("Y"));
			Test.ExpectedDamage = 20;
			Test.HitchAt = 0.35;
		}
		else if (Name == TEXT("cpu-guard"))
		{
			Test.Command = FName(TEXT("X"));
			Test.ExpectedDamage = 0;
			Test.HitchAt = -1.0;
			Test.bCpuDefenseForced = true;
		}
		else if (Name == TEXT("hit-reaction"))
		{
			Test.Command = FName(TEXT("X"));
			Test.HitchAt = -1.0;
			Test.bExpectHitReaction = true;
		}
		else if (Name == TEXT("hit-reaction-depleted"))
		{
			Test.Command = FName(TEXT("X"));
			Test.ExpectedDamage = 0;
			Test.HitchAt = -1.0;
			Test.bStartCpuDepleted = true;
			Test.bExpectNoHitReaction = true;
		}
		else if (Name == TEXT("hit-reaction-playback-failure"))
		{
			Test.Command = FName(TEXT("X"));
			Test.HitchAt = -1.0;
			Test.bForceHitReactionPlaybackFailure = true;
			Test.bExpectNoHitReaction = true;
		}
		else if (Name == TEXT("hit-reaction-repeat"))
		{
			Test.Command = FName(TEXT("X"));
			Test.ExpectedDamage = 20;
			Test.HitchAt = -1.0;
			Test.bExpectHitReaction = true;
			Test.bRequireReactionRestart = true;
		}
		else if (Name == TEXT("cpu-hit-reaction"))
		{
			Test.Command = FName(TEXT("X"));
			Test.HitchAt = -1.0;
			Test.bCpuAttacks = true;
			Test.bExpectHitReaction = true;
			Test.ExpectedDamage = 0;
			Test.ExpectedPlayerDamage = 10;
		}
		else if (Name == TEXT("cpu-guard-off"))
		{
			Test.Command = FName(TEXT("X"));
			Test.HitchAt = -1.0;
			Test.bToggleGuardOffBeforeAttack = true;
			Test.bExpectHitReaction = true;
		}
		else if (Name == TEXT("cpu-guard-off-during-reaction"))
		{
			Test.Command = FName(TEXT("X"));
			Test.ExpectedDamage = 0;
			Test.HitchAt = -1.0;
			Test.bCpuDefenseForced = true;
			Test.bToggleGuardOffDuringReaction = true;
		}
		else if (Name == TEXT("cpu-guard-mutual"))
		{
			Test.Command = FName(TEXT("X"));
			Test.HitchAt = -1.0;
			Test.bCpuDefenseForced = true;
			Test.bCpuAttacks = true;
			Test.bMutualAttacks = true;
			Test.bExpectHitReaction = true;
			Test.ExpectedDamage = 0;
			Test.ExpectedPlayerDamage = 10;
		}
		else
		{
			UE_LOG(LogTndaFighter, Error, TEXT("Unknown TndaHitboxScenario: %s"), *Name);
			return;
		}
		if (Name == TEXT("right-normal")) { Test.HitchAt = -1.0; }
		if (Name == TEXT("right-long")) { Test.HitchSeconds = 0.5f; }
		if (Name.EndsWith(TEXT("-miss")))
		{
			Test.Distance = 200.0f;
			Test.ExpectedDamage = 0;
		}
		Scenario.Emplace(MoveTemp(Test));
		TickHandle = FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);
	}

	/** 模組收尾時解除 delegate 並釋放弱參照案例狀態。 */
	void Unregister()
	{
		if (TickHandle.IsValid())
		{
			FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle);
		}
		Scenario.Reset();
	}
}

#endif
