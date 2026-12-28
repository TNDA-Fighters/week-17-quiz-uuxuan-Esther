// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR && !UE_BUILD_SHIPPING

#include "Fighting/FightingGameMode.h"
#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingCpuController.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Fighting/FightingHealthComponent.h"
#include "DataTable/TndaDamageReader.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"
#include "TndaFighter.h"

/** 僅以正式送招、位置／落地與開發期限刺激競合；不直接提交結算或寫角色終態。 */
struct FTimeoutFixture
{
	/** Automation 本體活到 latent 結束；PIE 物件只保留弱參照。 */
	FAutomationTestBase* Test = nullptr;
	FString Case;
	TWeakObjectPtr<AFightingGameMode> Mode;
	TWeakObjectPtr<AFightingCharacter> Player, Cpu, Attacker, Target;
	/** 角色 BeginPlay 完成後才註冊 World 委派；引擎逆序派發時先觀察真實落地，再由角色仲裁。 */
	FDelegateHandle PostTick, Hit, EndFrame;
	/** 保存引擎幀率；每次退出均還原，不修改資產或教師的下一回合長度。 */
	bool bFixed = GEngine->bUseFixedFrameRate;
	float FixedRate = GEngine->FixedFrameRate;
	double FixedDelta = FApp::GetFixedDeltaTime();
	/** 取樣進度及有界牆鐘期限；幀號來自真實回呼而非推算動畫秒數。 */
	double StartedWall = FPlatformTime::Seconds(), AttackTime = -1.0, ResultTime = -1.0, ResetDeadline = -1.0;
	uint64 HitFrame = 0, ExpiryFrame = 0, ResultFrame = 0, BothOutsideFrame = 0;
	int32 HitCount = 0, Round = 0;
	/** 0 定位 PIE 物件、1 等 Fight、3 等站位穩定、2 觀察正式競合。 */
	int32 Stage = 0;
	bool bPlacedOutside = false, bResetAccepted = false;
	FFightingRoundResult Frozen;
	/** 預期值只來自案例條件及正式 Damage Reader，不由當前結果倒推。 */
	int32 ExpectedAttackerHP = 100, ExpectedTargetHP = 0;

	/** 所有回呼先解除，再恢復暫時引擎設定；停止 PIE 由既有 latent 命令負責。 */
	~FTimeoutFixture()
	{
		FWorldDelegates::OnWorldPostActorTick.Remove(PostTick);
		AFightingCharacter::OnDebugHitResolved.Remove(Hit);
		FCoreDelegates::OnEndFrame.Remove(EndFrame);
		GEngine->bUseFixedFrameRate = bFixed;
		GEngine->FixedFrameRate = FixedRate;
		FApp::SetFixedDeltaTime(FixedDelta);
	}

	/** 名稱主體共用鏡像案例；player／cpu 表示正式攻擊者或單出界時的場內方。 */
	bool Is(const TCHAR* Prefix) const { return Case.StartsWith(Prefix); }

	/** 只接受本次 PIE／Round；落地與命中皆不得把期限延到未來。 */
	void Expire(uint64 Frame)
	{
		if (ExpiryFrame || !Mode.IsValid()) { return; }
		double Previous = -1.0;
		if (Mode->GetRoundTimer().RemainingSeconds == 0.0 || Mode->SetScenarioRoundTime(Round, 0.0, Previous))
		{
			ExpiryFrame = Frame;
		}
	}

	/** 第一次正式非格擋命中才建立到期或定案前 Reset，互擊的第二筆仍需完整處理。 */
	void OnHit(AFightingCharacter* Source, AFightingCharacter* Victim, uint64 Frame)
	{
		if (Stage != 2 || !Mode.IsValid() || Source->GetWorld() != Mode->GetWorld()
			|| (Source != Attacker.Get() && !(Is(TEXT("double-ko")) && Source == Target.Get()))) { return; }
		++HitCount;
		if (!HitFrame) { HitFrame = Frame; }
		Test->TestEqual(TEXT("每筆互擊都是同一引擎幀"), Frame, HitFrame);
		Expire(Frame);
		if (Is(TEXT("reset-before")))
		{
			bResetAccepted = Mode->RequestRoundReset();
			Test->TestTrue(TEXT("幀末定案前正式 Reset 受理"), bResetAccepted);
		}
	}

	/** 真正 Movement 落地後、正式角色幀末前取樣；不設定 CurrentFloor 或假造落地旗標。 */
	void OnPostTick(UWorld* World, ELevelTick, float)
	{
		if (Stage != 2 || !Mode.IsValid() || World != Mode->GetWorld() || !Mode->IsRoundFight()) { return; }
		if (Is(TEXT("ring")) || Is(TEXT("double-ring")) || Is(TEXT("mixed")))
		{
			auto Outside = [](AFightingCharacter* Actor)
			{
				const UCharacterMovementComponent* Movement = Actor->GetCharacterMovement();
				return Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor() && !Actor->IsStandingOnArenaFloor();
			};
			if (Outside(Target.Get()) && Outside(Attacker.Get())) { BothOutsideFrame = GFrameCounter; }
			if (Outside(Target.Get()) && (Is(TEXT("ring-")) || BothOutsideFrame == GFrameCounter)) { Expire(GFrameCounter); }
		}
		if (Mode->GetRoundTimer().RemainingSeconds == 0.0) { Expire(GFrameCounter); }
	}

	/** 結算當幀核對實際命中／落地、到期、正式比分與公開結果；之後只驗快照不變。 */
	void Observe()
	{
		if (Stage != 2 || !Mode.IsValid()) { return; }
		const FFightingRoundResult Result = Mode->GetRoundResult();
		if (!Result.bValid || ResultFrame) { return; }
		ResultFrame = GFrameCounter;
		Frozen = Result;
		ResultTime = Mode->GetWorld()->GetTimeSeconds();
		ResetDeadline = ResultTime + Mode->GetRoundWaitRemainingSeconds();
		Test->TestEqual(TEXT("首次到期與正式結果同幀"), ResultFrame, ExpiryFrame);
		Test->TestEqual(TEXT("結果所屬回合"), Result.Round, Round);
		Test->TestEqual(TEXT("凍結剩餘時間"), Result.RemainingSeconds, 0.0);
		if (!Is(TEXT("ring")) && !Is(TEXT("double-ring")))
		{
			Test->TestEqual(TEXT("正式命中與到期同幀"), HitFrame, ExpiryFrame);
			Test->TestEqual(TEXT("實際命中次數"), HitCount, Is(TEXT("double-ko")) ? 2 : 1);
		}
		const bool bDraw = Is(TEXT("double")) || Is(TEXT("mixed")) || Is(TEXT("draw"));
		const EFightingRoundReason Reason = Is(TEXT("double-ko")) ? EFightingRoundReason::DoubleKO
			: Is(TEXT("double-ring")) ? EFightingRoundReason::DoubleRingOut : Is(TEXT("ring")) ? EFightingRoundReason::RingOut
			: Is(TEXT("mixed")) ? EFightingRoundReason::MixedKnockout
			: Is(TEXT("flip")) || Is(TEXT("draw")) ? EFightingRoundReason::TimeOver : EFightingRoundReason::KO;
		Test->TestEqual(TEXT("正式原因優先序"), Result.Reason, Reason);
		Test->TestEqual(TEXT("雙方同幀落敗或相等 HP 才平手"), Result.bDraw, bDraw);
		Test->TestEqual(TEXT("鏡像勝方"), Result.Winner, bDraw ? EFightingRoundWinner::None
			: Attacker == Player ? EFightingRoundWinner::Player : EFightingRoundWinner::Cpu);
		Test->TestEqual(TEXT("攻擊者最終 HP"), Attacker == Player ? Result.PlayerHealth : Result.CpuHealth, ExpectedAttackerHP);
		Test->TestEqual(TEXT("受擊者最終 HP"), Target == Player ? Result.PlayerHealth : Result.CpuHealth, ExpectedTargetHP);
		const FFightingMatchState Match = Mode->GetMatchState();
		Test->TestEqual(TEXT("正式玩家勝利才加一勝"), Match.PlayerWins, !bDraw && Attacker == Player ? 1 : 0);
		Test->TestEqual(TEXT("正式 CPU 勝利才加一勝"), Match.CpuWins, !bDraw && Attacker == Cpu ? 1 : 0);
		Test->TestEqual(TEXT("第一交手定案不提前推進顯示號"), Match.DisplayRound, 1);
		Test->TestFalse(TEXT("第一交手不能結束整場"), Match.bFinished);
		if (Is(TEXT("mixed")))
		{
			Test->TestEqual(TEXT("雙方真實落地場外與命中同幀"), BothOutsideFrame, HitFrame);
			Test->TestEqual(TEXT("同角色歸零及落地出界保留 Depleted"), Target == Player ? Result.PlayerCause : Result.CpuCause, EFightingKnockOutCause::Depleted);
			Test->TestEqual(TEXT("另一方實際落地出界"), Attacker == Player ? Result.PlayerCause : Result.CpuCause, EFightingKnockOutCause::RingOut);
		}
		UE_LOG(LogTndaFighter, Display, TEXT("Timeout PIE evidence: case=%s round=%d hit_frame=%llu expiry_frame=%llu result_frame=%llu both_outside_frame=%llu hits=%d player_hp=%d cpu_hp=%d remaining=%.6f"),
			*Case, Round, HitFrame, ExpiryFrame, ResultFrame, BothOutsideFrame, HitCount, Result.PlayerHealth, Result.CpuHealth, Result.RemainingSeconds);
		if (Is(TEXT("reset-after")))
		{
			bResetAccepted = Mode->RequestRoundReset();
			Test->TestTrue(TEXT("同幀定案後 Reset 受理"), bResetAccepted);
			Test->TestTrue(TEXT("定案後 Reset 保留最近結果"), Mode->GetLatestRoundResult().bValid);
		}
	}
};

/** 只安排條件及取樣，採用現有 Editor PIE 生命週期。 */
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FVerifyTimeout, TSharedPtr<FTimeoutFixture>, Fixture);
bool FVerifyTimeout::Update()
{
	FTimeoutFixture& F = *Fixture;
	if (FPlatformTime::Seconds() - F.StartedWall > 18.0) { F.Test->AddError(TEXT("精確到期 PIE 逾時")); return true; }
	UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
	if (!World) { return false; }
	if (F.Stage == 0)
	{
		F.Mode = World->GetAuthGameMode<AFightingGameMode>();
		for (TActorIterator<AFightingPlayerCharacter> It(World); It; ++It) { F.Player = *It; break; }
		for (TActorIterator<AFightingCpuCharacter> It(World); It; ++It) { F.Cpu = *It; break; }
		if (!F.Mode.IsValid() || !F.Player.IsValid() || !F.Cpu.IsValid()) { return false; }
		CastChecked<AFightingCpuController>(F.Cpu->GetController())->SetAIEnabled(false);
		CastChecked<AFightingCpuCharacter>(F.Cpu.Get())->SetDefenseOverride(EFightingCpuDefenseOverride::Disabled);
		F.Attacker = F.Case.EndsWith(TEXT("player")) ? F.Player : F.Cpu;
		F.Target = F.Attacker == F.Player ? F.Cpu : F.Player;
		F.PostTick = FWorldDelegates::OnWorldPostActorTick.AddRaw(&F, &FTimeoutFixture::OnPostTick);
		GEngine->bUseFixedFrameRate = true;
		GEngine->FixedFrameRate = 60.0f;
		FApp::SetFixedDeltaTime(1.0 / 60.0);
		F.Stage = 1;
	}
	if (F.Stage == 1 && F.Mode->IsRoundFight())
	{
		F.Player->SetActorLocation(FVector(1800, 1663, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
		F.Cpu->SetActorLocation(FVector(1800, 1748, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
		F.Player->GetCharacterMovement()->MaxWalkSpeed = 0;
		F.Cpu->GetCharacterMovement()->MaxWalkSpeed = 0;
		F.Round = F.Mode->GetRoundNumber();
		F.AttackTime = World->GetTimeSeconds();
		F.Stage = 3;
		return false;
	}
	if (F.Stage == 3 && World->GetTimeSeconds() - F.AttackTime > .15)
	{
		F.Stage = 2;
		F.AttackTime = World->GetTimeSeconds();
		if (F.Is(TEXT("ring")) || F.Is(TEXT("double-ring")))
		{
			F.ExpectedTargetHP = 100;
			F.Attacker->SetActorLocation(FVector(1500, F.Is(TEXT("double-ring")) ? 730 : 1000, 330), false, nullptr, ETeleportType::TeleportPhysics);
			F.Target->SetActorLocation(FVector(1500, 830, 330), false, nullptr, ETeleportType::TeleportPhysics);
			F.Attacker->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			F.Target->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			return false;
		}
		if (!F.Is(TEXT("flip")) && !F.Is(TEXT("draw"))) { F.Target->GetHealthComponent()->ApplyDamage(99); }
		if (F.Is(TEXT("double-ko"))) { F.Attacker->GetHealthComponent()->ApplyDamage(99); F.ExpectedAttackerHP = 0; }
		F.Test->TestEqual(TEXT("正式 6X 起招"), F.Attacker->SubmitCommand(TEXT("X"), {6}), EFightingCommandResult::Started);
		if (F.Is(TEXT("double-ko"))) { F.Test->TestEqual(TEXT("鏡像正式互擊"), F.Target->SubmitCommand(TEXT("X"), {6}), EFightingCommandResult::Started); }
		if (F.Is(TEXT("flip")) || F.Is(TEXT("draw")))
		{
			FTndaDamage Damage;
			F.Test->TestTrue(TEXT("讀正式傷害"), UTndaDamageReader::TryGetDamage(World->GetGameInstance(), F.Attacker->CurrentAttack.DamageId, Damage));
			F.ExpectedTargetHP = 100 - Damage.Damage;
			F.ExpectedAttackerHP = 100 - (F.Is(TEXT("draw")) ? Damage.Damage : Damage.Damage / 2);
			F.Attacker->GetHealthComponent()->ApplyDamage(100 - F.ExpectedAttackerHP);
		}
		if (F.Is(TEXT("stall")))
		{
			double Previous = -1;
			F.Test->TestTrue(TEXT("到期前配置短期限"), F.Mode->SetScenarioRoundTime(F.Round, .15, Previous));
			GEngine->FixedFrameRate = 1.0f / .3f;
			FApp::SetFixedDeltaTime(.3);
		}
		return false;
	}
	if (F.Stage != 2) { return false; }
	if (F.Is(TEXT("mixed")) && !F.bPlacedOutside && World->GetTimeSeconds() - F.AttackTime >= 12.9 / 60.0)
	{
		// 秒數只安排落地刺激；實際通過仍須命中、Movement 落地與結果的同幀證據。
		F.Player->SetActorLocation(FVector(1500, 745, 292.15), false);
		F.Cpu->SetActorLocation(FVector(1500, 830, 292.15), false);
		F.bPlacedOutside = true;
	}
	if (F.bResetAccepted && F.Mode->GetRoundNumber() == F.Round + 1 && F.Mode->IsRoundFight())
	{
		F.Test->TestTrue(TEXT("Reset 次局完整倒數"), F.Mode->GetRoundTimer().RemainingSeconds > 59.8);
		F.Test->TestEqual(TEXT("定案前後 Reset 的結果保存邊界"), F.Mode->GetLatestRoundResult().bValid, F.Is(TEXT("reset-after")));
		if (F.Is(TEXT("reset-before"))) { F.Test->TestEqual(TEXT("定案前 Reset 沒有發布結果"), F.ResultFrame, uint64(0)); }
		return true;
	}
	if (F.ResultFrame && !F.Is(TEXT("reset-after")) && World->GetTimeSeconds() - F.ResultTime > 1.0)
	{
		const FFightingRoundResult Current = F.Mode->GetRoundResult();
		F.Test->TestEqual(TEXT("晚到流程不改原因"), Current.Reason, F.Frozen.Reason);
		F.Test->TestEqual(TEXT("晚到流程不改 HP"), Current.PlayerHealth, F.Frozen.PlayerHealth);
		F.Test->TestEqual(TEXT("晚到流程不改 HP"), Current.CpuHealth, F.Frozen.CpuHealth);
		F.Test->TestTrue(TEXT("兩秒等待不重啟"), FMath::Abs(World->GetTimeSeconds() + F.Mode->GetRoundWaitRemainingSeconds() - F.ResetDeadline) < .001);
		return true;
	}
	return false;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FFightingTimeoutTest,
	"TndaFighter.Fighting.Timeout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 每個正式競合均交換攻受身分，不假定玩家先被處理。 */
void FFightingTimeoutTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const TCHAR* Case : {TEXT("ko"), TEXT("double-ko"), TEXT("ring"), TEXT("double-ring"), TEXT("mixed"), TEXT("flip"), TEXT("draw"), TEXT("reset-before"), TEXT("reset-after"), TEXT("stall")})
	{
		for (const TCHAR* Side : {TEXT("player"), TEXT("cpu")})
		{
			const FString Name = FString::Printf(TEXT("%s-%s"), Case, Side);
			Names.Add(Name); Commands.Add(Name);
		}
	}
}

/** 使用真實 stage1 PIE；回呼保存弱 fixture，停止時不留下全域訂閱。 */
bool FFightingTimeoutTest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld) { AddError(TEXT("需要已停止 PIE 的 stage1 Editor")); return false; }
	auto Fixture = MakeShared<FTimeoutFixture>();
	Fixture->Test = this;
	Fixture->Case = Parameters;
	const TWeakPtr<FTimeoutFixture> Weak = Fixture;
	Fixture->Hit = AFightingCharacter::OnDebugHitResolved.AddLambda([Weak](AFightingCharacter* A, AFightingCharacter* B, uint64 Frame)
	{
		if (auto F = Weak.Pin()) { F->OnHit(A, B, Frame); }
	});
	Fixture->EndFrame = FCoreDelegates::OnEndFrame.AddLambda([Weak]() { if (auto F = Weak.Pin()) { F->Observe(); } });
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FVerifyTimeout(Fixture));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
