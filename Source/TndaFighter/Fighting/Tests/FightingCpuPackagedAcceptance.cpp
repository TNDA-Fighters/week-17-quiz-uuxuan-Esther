// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if !UE_BUILD_SHIPPING

#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingCpuController.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Fighting/FightingHealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "EnhancedPlayerInput.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TndaFighter.h"
#include "UnrealClient.h"

namespace FightingCpuPackagedAcceptance
{
	/** 顯式命令列驗收的純觀察資料；不保存 Pawn／World，也不替正式 AI 送招或定位。 */
	struct FScenario
	{
		/** 逾時採真實時間，決策等待的斷言仍採 World 遊戲時間。 */
		double StartedWall = FPlatformTime::Seconds();
		/** 每個真實 World Tick 累計，用於證明實際遊戲持續執行。 */
		int32 Ticks = 0;
		/** 已完成完整淡出的攻擊組數；第三組結束後才允許通過。 */
		int32 CompletedGroups = 0;
		/** 前幀共同攻擊鎖，用於辨識完整收尾，而非依 Montage ID 猜測。 */
		bool bWasAttacking = false;
		/** 至少一組正式 X→Y 與實際扣血才算成功。 */
		bool bSawCombo = false;
		/** 已回報後不重複要求結束程序。 */
		bool bFinished = false;
		/** 本組實際招式順序；只觀察，不作為 AI 候選或輸入。 */
		TArray<int32> Ids;
		/** 前組完整收尾時間；負值表示還沒有前組。 */
		float FinishedAt = -1.0f;
		/** 本組開始時位置；攻擊／等待期間不得主動追趕。 */
		FVector GroupLocation = FVector::ZeroVector;
		/** 外部腳本指定的實際畫面檔；第一組收尾後擷取，結束前留足渲染幀。 */
		FString ScreenshotPath;
	};

	/** 一般遊戲不建立此狀態；只在 -TndaCpuAcceptance 時啟用。 */
	static TOptional<FScenario> Scenario;

	/** Development 打包版的防禦整合 smoke；所有輸入仍走正式 Enhanced Input 與命中鏈路。 */
	enum class EDefenseAcceptanceStage : uint8
	{
		/** 載入輸入資產、停用正式 AI 並建立左側案例站位。 */
		Initialize,
		/** 等待空閒後注入左側 A 並要求 CPU 出 X。 */
		StartLeftGuard,
		/** 持續左側 A，觀察玩家零傷害與 AM_Def。 */
		ObserveLeftGuard,
		/** 換到右側後注入 D 並要求 CPU 出 X。 */
		StartRightGuard,
		/** 持續右側 D，觀察玩家零傷害與 AM_Def。 */
		ObserveRightGuard,
		/** 開啟強制覆寫並由玩家對 CPU 出 X。 */
		StartForcedGuard,
		/** 觀察 CPU 的 CpuForced 零傷害與 AM_Def。 */
		ObserveForcedGuard,
		/** 關閉強制覆寫、設定 seed 並讓正式 AI 恢復前先穩定站位。 */
		PrepareFormalGuard,
		/** 啟用 AI 並開始正式 X→Y 防禦案例。 */
		StartFormalGuard,
		/** 觀察 Preparing、Defending、AM_Def、Debug 與最終等待。 */
		ObserveFormalGuard
	};

	/** Development 打包版防禦 smoke 的短期狀態；程序退出後不保存 Pawn 或 World。 */
	struct FDefenseScenario
	{
		/** 真實時間逾時基準，避免 World 暫停時 fixture 永久掛住。 */
		double StartedWall = FPlatformTime::Seconds();
		/** 目前階段的 World 遊戲秒起點；等待與攻擊觀察不使用 wall-clock 判定。 */
		float StageStarted = 0.0f;
		/** 具名 smoke 階段；每階段只負責一個操作或觀察窗口。 */
		EDefenseAcceptanceStage Stage = EDefenseAcceptanceStage::Initialize;
		/** 該命中案例開始前的受擊者 HP，供 Guard 零傷害斷言。 */
		int32 HealthBefore = 0;
		/** 觀察窗口內至少一幀播放過 AM_Def。 */
		bool bObservedDefenseMontage = false;
		/** 正式 CPU 案例至少一幀進入 Preparing。 */
		bool bObservedPrepare = false;
		/** 正式 CPU 案例至少一幀進入 Defending。 */
		bool bObservedDefense = false;
		/** 正式 X 的 Preorder 內只提交一次 Y，避免 fixture 自身重送。 */
		bool bFormalFollowupSubmitted = false;
		/** 正式案例曾成功開啟既有 Combat Debug，收尾另驗證已關閉。 */
		bool bDebugEnabled = false;
		/** 正式 IA_Move 資產；透過 EnhancedPlayerInput 注入，不直接改 Gameplay 防禦旗標。 */
		TObjectPtr<const UInputAction> MoveAction = nullptr;
	};

	/** 只有明確命令列旗標才建立，普通 Development 遊戲不啟動 fixture。 */
	static TOptional<FDefenseScenario> DefenseScenario;
	/** 模組關閉時解除回呼，沒有跨執行期的角色參照。 */
	static FDelegateHandle TickHandle;
	/** 防禦驗收使用獨立回呼，避免和既有 CPU 驗收共用生命週期。 */
	static FDelegateHandle DefenseTickHandle;

	/** 只讀角色主 AnimInstance，確認防禦規則同時產生既有 AM_Def 視覺回饋。 */
	static bool IsDefenseMontagePlaying(const AFightingCharacter& Fighter)
	{
		const UAnimMontage* DefenseMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Def.AM_Def"));
		const UAnimInstance* Anim = Fighter.GetMesh()->GetAnimInstance();
		return IsValid(DefenseMontage) && IsValid(Anim) && Anim->Montage_IsPlaying(DefenseMontage);
	}

	/** 以固定場地座標建立左右與距離，並停止前一案例殘留速度。 */
	static void PlacePair(AFightingPlayerCharacter& Player, AFightingCpuCharacter& Cpu, bool bPlayerOnLeft, float Distance)
	{
		const FVector Low(1800.0f, 1663.0f, 302.1f);
		const FVector High(1800.0f, 1663.0f + Distance, 302.1f);
		Player.SetActorLocation(bPlayerOnLeft ? Low : High, false, nullptr, ETeleportType::TeleportPhysics);
		Cpu.SetActorLocation(bPlayerOnLeft ? High : Low, false, nullptr, ETeleportType::TeleportPhysics);
		Player.GetCharacterMovement()->StopMovementImmediately();
		Cpu.GetCharacterMovement()->StopMovementImmediately();
	}

	/** 透過正式 EnhancedPlayerInput 注入 IA_Move 水平軸；輸入鏈無效時立即回報失敗。 */
	static bool InjectMove(AFightingPlayerCharacter& Player, const UInputAction* MoveAction, float Horizontal)
	{
		const APlayerController* Controller = Cast<APlayerController>(Player.GetController());
		UEnhancedPlayerInput* Input = Controller ? Cast<UEnhancedPlayerInput>(Controller->PlayerInput) : nullptr;
		if (!IsValid(Input) || !IsValid(MoveAction)) { return false; }
		Input->InjectInputForAction(MoveAction, FInputActionValue(FVector2D(Horizontal, 0.0f)));
		return true;
	}

	/** 寫出可機讀 marker 並要求程序退出；外部驗收另核對真實 process exit code。 */
	static void FinishDefense(bool bPassed, const TCHAR* Reason)
	{
		UE_LOG(LogTndaFighter, Display, TEXT("DEFENSE_ACCEPTANCE result=%s reason=%s"),
			bPassed ? TEXT("PASS") : TEXT("FAIL"), Reason);
		UE_LOG(LogTndaFighter, Display, TEXT("TEST COMPLETE. EXIT CODE: %d"), bPassed ? 0 : 1);
		FPlatformMisc::RequestExit(false);
	}

	/** 依序驗證玩家左右後退、強制 CPU 防禦、正式 CPU 防禦與 Debug 關閉。 */
	static void TickDefense(UWorld* World, ELevelTick TickType, float DeltaSeconds)
	{
		if (!DefenseScenario || !World || World->WorldType != EWorldType::Game || TickType != LEVELTICK_All) { return; }
		FDefenseScenario& Test = DefenseScenario.GetValue();
		if (FPlatformTime::Seconds() - Test.StartedWall > 45.0) { FinishDefense(false, TEXT("timeout")); return; }

		AFightingPlayerCharacter* Player = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
		AFightingCpuCharacter* Cpu = IsValid(Player) ? Cast<AFightingCpuCharacter>(Player->GetOpponent()) : nullptr;
		AFightingCpuController* Controller = IsValid(Cpu) ? Cast<AFightingCpuController>(Cpu->GetController()) : nullptr;
		if (!IsValid(Player) || !IsValid(Cpu) || !IsValid(Controller)) { return; }
		const float Now = World->GetTimeSeconds();
		const bool bPairIdle = !Player->IsAttacking() && !Cpu->IsAttacking() && !Player->IsInReaction() && !Cpu->IsInReaction();

		if (Test.Stage == EDefenseAcceptanceStage::Initialize)
		{
			Test.MoveAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Fighting/Input/Actions/IA_Move.IA_Move"));
			if (!IsValid(Test.MoveAction)) { FinishDefense(false, TEXT("move-action-missing")); return; }
			Controller->SetAIEnabled(false);
			GEngine->Exec(World, TEXT("tnda.Debug.CPUDefense auto"));
			GEngine->Exec(World, TEXT("tnda.Debug.ShowCombatDebug off"));
			Player->GetCharacterMovement()->MaxWalkSpeed = 0.0f;
			PlacePair(*Player, *Cpu, true, 80.0f);
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::StartLeftGuard;
			return;
		}

		if (Test.Stage == EDefenseAcceptanceStage::StartLeftGuard && bPairIdle && Now - Test.StageStarted >= 0.25f)
		{
			if (!InjectMove(*Player, Test.MoveAction, -1.0f) || !Cpu->TryExecuteCommand(TEXT("X"), {}))
			{
				FinishDefense(false, TEXT("left-start")); return;
			}
			Test.HealthBefore = Player->GetHealthComponent()->CurrentHealth;
			Test.bObservedDefenseMontage = false;
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::ObserveLeftGuard;
			return;
		}
		if (Test.Stage == EDefenseAcceptanceStage::ObserveLeftGuard)
		{
			if (!InjectMove(*Player, Test.MoveAction, -1.0f)) { FinishDefense(false, TEXT("left-input")); return; }
			Test.bObservedDefenseMontage |= IsDefenseMontagePlaying(*Player);
			if (Now - Test.StageStarted < 1.6f) { return; }
			const bool bLeftGuard = Player->GetHealthComponent()->CurrentHealth == Test.HealthBefore
				&& Test.bObservedDefenseMontage
				&& Player->GetLastResolvedDefenseSource() == EFightingDefenseSource::PlayerBackward;
			if (!bLeftGuard) { FinishDefense(false, TEXT("left-guard")); return; }
			InjectMove(*Player, Test.MoveAction, 0.0f);
			PlacePair(*Player, *Cpu, false, 80.0f);
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::StartRightGuard;
			return;
		}

		if (Test.Stage == EDefenseAcceptanceStage::StartRightGuard && bPairIdle && Now - Test.StageStarted >= 0.25f)
		{
			if (!InjectMove(*Player, Test.MoveAction, 1.0f) || !Cpu->TryExecuteCommand(TEXT("X"), {}))
			{
				FinishDefense(false, TEXT("right-start")); return;
			}
			Test.HealthBefore = Player->GetHealthComponent()->CurrentHealth;
			Test.bObservedDefenseMontage = false;
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::ObserveRightGuard;
			return;
		}
		if (Test.Stage == EDefenseAcceptanceStage::ObserveRightGuard)
		{
			if (!InjectMove(*Player, Test.MoveAction, 1.0f)) { FinishDefense(false, TEXT("right-input")); return; }
			Test.bObservedDefenseMontage |= IsDefenseMontagePlaying(*Player);
			if (Now - Test.StageStarted < 1.6f) { return; }
			const bool bRightGuard = Player->GetHealthComponent()->CurrentHealth == Test.HealthBefore
				&& Test.bObservedDefenseMontage
				&& Player->GetLastResolvedDefenseSource() == EFightingDefenseSource::PlayerBackward;
			if (!bRightGuard) { FinishDefense(false, TEXT("right-guard")); return; }
			InjectMove(*Player, Test.MoveAction, 0.0f);
			GEngine->Exec(World, TEXT("tnda.Debug.CPUDefense on"));
			PlacePair(*Player, *Cpu, true, 80.0f);
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::StartForcedGuard;
			return;
		}

		if (Test.Stage == EDefenseAcceptanceStage::StartForcedGuard && bPairIdle && Now - Test.StageStarted >= 0.25f)
		{
			Test.HealthBefore = Cpu->GetHealthComponent()->CurrentHealth;
			Test.bObservedDefenseMontage = false;
			if (!Player->TryExecuteCommand(TEXT("X"), {})) { FinishDefense(false, TEXT("forced-start")); return; }
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::ObserveForcedGuard;
			return;
		}
		if (Test.Stage == EDefenseAcceptanceStage::ObserveForcedGuard)
		{
			Test.bObservedDefenseMontage |= IsDefenseMontagePlaying(*Cpu);
			if (Now - Test.StageStarted < 1.6f) { return; }
			const bool bForcedGuard = Cpu->GetHealthComponent()->CurrentHealth == Test.HealthBefore
				&& Test.bObservedDefenseMontage
				&& Cpu->GetLastResolvedDefenseSource() == EFightingDefenseSource::CpuForced;
			if (!bForcedGuard) { FinishDefense(false, TEXT("forced-guard")); return; }
			GEngine->Exec(World, TEXT("tnda.Debug.CPUDefense auto"));
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::PrepareFormalGuard;
			return;
		}

		if (Test.Stage == EDefenseAcceptanceStage::PrepareFormalGuard && bPairIdle && Now - Test.StageStarted >= 0.25f)
		{
			PlacePair(*Player, *Cpu, true, 110.0f);
			Cpu->SetAIRandomSeed(1);
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::StartFormalGuard;
			return;
		}
		if (Test.Stage == EDefenseAcceptanceStage::StartFormalGuard && bPairIdle && Now - Test.StageStarted >= 0.25f)
		{
			Controller->SetAIEnabled(true);
			if (!Player->TryExecuteCommand(TEXT("X"), {})) { FinishDefense(false, TEXT("formal-start")); return; }
			PlacePair(*Player, *Cpu, true, 80.0f);
			GEngine->Exec(World, TEXT("tnda.Debug.ShowCombatDebug on"));
			Test.bDebugEnabled = Player->bShowCombatDebug;
			Test.HealthBefore = Cpu->GetHealthComponent()->CurrentHealth;
			Test.bObservedDefenseMontage = false;
			Test.bObservedPrepare = false;
			Test.bObservedDefense = false;
			Test.StageStarted = Now;
			Test.Stage = EDefenseAcceptanceStage::ObserveFormalGuard;
			return;
		}
		if (Test.Stage == EDefenseAcceptanceStage::ObserveFormalGuard)
		{
			if (!Test.bFormalFollowupSubmitted && Player->IsCommandPreorderOpen())
			{
				Test.bFormalFollowupSubmitted = Player->SubmitCommand(TEXT("Y"), {}) != EFightingCommandResult::Rejected;
			}
			Test.bObservedPrepare |= Cpu->AIDefensePhase == EFightingCpuDefensePhase::Preparing;
			Test.bObservedDefense |= Cpu->AIDefensePhase == EFightingCpuDefensePhase::Defending;
			Test.bObservedDefenseMontage |= IsDefenseMontagePlaying(*Cpu);
			if (Now - Test.StageStarted < 1.8f) { return; }
			const FString CpuDebug = Cpu->GetAIDebugText();
			const FString PlayerDebug = Player->GetBackwardGuardDebugText();
			GEngine->Exec(World, TEXT("tnda.Debug.ShowCombatDebug off"));
			const bool bFormalGuard = Cpu->GetHealthComponent()->CurrentHealth == Test.HealthBefore
				&& Test.bObservedPrepare && Test.bObservedDefense && Test.bObservedDefenseMontage
				&& Cpu->GetLastResolvedDefenseSource() == EFightingDefenseSource::CpuAI;
			const bool bDebug = Test.bDebugEnabled && !Player->bShowCombatDebug
				&& CpuDebug.Contains(TEXT("Defense")) && CpuDebug.Contains(TEXT("Sequence"))
				&& CpuDebug.Contains(TEXT("Roll")) && CpuDebug.Contains(TEXT("Forced off"))
				&& PlayerDebug.Contains(TEXT("1P Guard:")) && PlayerDebug.Contains(TEXT("Last"));
			UE_LOG(LogTndaFighter, Display,
				TEXT("DEFENSE_ACCEPTANCE formal health=%d/%d prepare=%d defense=%d montage=%d source=%d phase=%d stage=%s debug=%d"),
				Cpu->GetHealthComponent()->CurrentHealth, Test.HealthBefore, Test.bObservedPrepare, Test.bObservedDefense,
				Test.bObservedDefenseMontage, static_cast<int32>(Cpu->GetLastResolvedDefenseSource()),
				static_cast<int32>(Cpu->AIDefensePhase), *Cpu->AIStage.ToString(), bDebug);
			FinishDefense(bFormalGuard && bDebug, !bFormalGuard ? TEXT("formal-guard") : !bDebug ? TEXT("debug") : TEXT("ok"));
		}
	}

	/** 回報可機讀結果並正常退出；外部腳本同時核對 marker 與真實 Game process exit code。 */
	static void Finish(bool bPassed, const TCHAR* Reason)
	{
		FScenario& Test = Scenario.GetValue();
		Test.bFinished = true;
		UE_LOG(LogTndaFighter, Display, TEXT("CPU_ACCEPTANCE result=%s reason=%s groups=%d ticks=%d seed=7"),
			bPassed ? TEXT("PASS") : TEXT("FAIL"), Reason, Test.CompletedGroups, Test.Ticks);
		UE_LOG(LogTndaFighter, Display, TEXT("TEST COMPLETE. EXIT CODE: %d"), bPassed ? 0 : 1);
		FPlatformMisc::RequestExit(false);
	}

	/** 只接受真正 Game World 的後段 Tick，讀取正式角色／StateTree／Montage 與 Health 結果。 */
	static void Tick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
	{
		if (!Scenario || Scenario->bFinished || !World || World->WorldType != EWorldType::Game || TickType != LEVELTICK_All) { return; }
		FScenario& Test = Scenario.GetValue();
		if (FPlatformTime::Seconds() - Test.StartedWall > 30.0) { Finish(false, TEXT("timeout")); return; }
		AFightingPlayerCharacter* Player = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
		AFightingCpuCharacter* Cpu = IsValid(Player) ? Cast<AFightingCpuCharacter>(Player->GetOpponent()) : nullptr;
		AFightingCpuController* Controller = IsValid(Cpu) ? Cast<AFightingCpuController>(Cpu->GetController()) : nullptr;
		if (!IsValid(Controller)) { return; }
		const float Now = World->GetTimeSeconds();
		const float Distance = FVector::Dist2D(Player->GetActorLocation(), Cpu->GetActorLocation());
		if (Test.Ticks++ == 0)
		{
			TInlineComponentArray<UStateTreeAIComponent*> Trees;
			Controller->GetComponents(Trees);
			if (Trees.Num() != 1 || !Controller->IsAIEnabled() || Distance <= 150.0f)
			{
				Finish(false, TEXT("formal-startup")); return;
			}
			Cpu->SetAIRandomSeed(7);
			Player->bShowCombatDebug = true;
			UE_LOG(LogTndaFighter, Display, TEXT("CPU_ACCEPTANCE startup time=%.6f distance=%.3f tree_count=%d seed=7"), Now, Distance, Trees.Num());
		}
		const bool bAttacking = Cpu->IsAttacking();
		if (bAttacking)
		{
			if (Cpu->AIWaitRemaining != 0.0f) { Finish(false, TEXT("early-wait")); return; }
			if (!Test.bWasAttacking)
			{
				const float Gap = Test.FinishedAt < 0.0f ? -1.0f : Now - Test.FinishedAt;
				if (Distance > 100.1f || (Gap >= 0.0f && Gap < 0.79f)) { Finish(false, TEXT("distance-or-wait")); return; }
				Test.Ids.Reset();
				Test.GroupLocation = Cpu->GetActorLocation();
				UE_LOG(LogTndaFighter, Display, TEXT("CPU_ACCEPTANCE group_start time=%.6f gap=%.6f distance=%.3f"), Now, Gap, Distance);
			}
			if (Test.Ids.IsEmpty() || Test.Ids.Last() != Cpu->CurrentAttack.Id)
			{
				Test.Ids.Add(Cpu->CurrentAttack.Id);
				UE_LOG(LogTndaFighter, Display, TEXT("CPU_ACCEPTANCE attack time=%.6f id=%d position=%.6f hp=%d"),
					Now, Cpu->CurrentAttack.Id, Cpu->GetAttackPosition(), Player->GetHealthComponent()->CurrentHealth);
			}
			if (Test.Ids.Num() > 2) { Finish(false, TEXT("third-attack")); return; }
		}
		else if (Test.bWasAttacking)
		{
			Test.FinishedAt = Now;
			++Test.CompletedGroups;
			Test.bSawCombo |= Test.Ids == TArray<int32>{1, 3};
			UE_LOG(LogTndaFighter, Display, TEXT("CPU_ACCEPTANCE group_end time=%.6f hp=%d wait=%.6f"),
				Now, Player->GetHealthComponent()->CurrentHealth, Cpu->AIWaitRemaining);
			if (Test.CompletedGroups == 1 && !Test.ScreenshotPath.IsEmpty())
			{
				FScreenshotRequest::RequestScreenshot(Test.ScreenshotPath, true, false);
			}
		}
		if ((bAttacking || Cpu->AIWaitRemaining > 0.0f)
			&& FVector::Dist2D(Test.GroupLocation, Cpu->GetActorLocation()) > 0.3f)
		{
			Finish(false, TEXT("chasing-during-lock")); return;
		}
		Test.bWasAttacking = bAttacking;
		if (Test.CompletedGroups >= 3)
		{
			Finish(Test.bSawCombo && Player->GetHealthComponent()->CurrentHealth < 100 && Test.Ticks > 100,
				TEXT("autonomous-battle"));
		}
	}

	/** 模組啟動時只檢查顯式測試旗標；正常遊戲不掛 Tick，不改種子或 Debug。 */
	void Register()
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("TndaDefenseAcceptance")))
		{
			DefenseScenario.Emplace();
			DefenseTickHandle = FWorldDelegates::OnWorldPostActorTick.AddStatic(&TickDefense);
			return;
		}
		if (!FParse::Param(FCommandLine::Get(), TEXT("TndaCpuAcceptance"))) { return; }
		Scenario.Emplace();
		FParse::Value(FCommandLine::Get(), TEXT("TndaCpuScreenshot="), Scenario->ScreenshotPath);
		TickHandle = FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);
	}

	/** 模組結束時解除回呼並丟棄純觀察資料。 */
	void Unregister()
	{
		if (TickHandle.IsValid()) { FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle); }
		if (DefenseTickHandle.IsValid()) { FWorldDelegates::OnWorldPostActorTick.Remove(DefenseTickHandle); }
		Scenario.Reset();
		DefenseScenario.Reset();
	}
}

#endif
