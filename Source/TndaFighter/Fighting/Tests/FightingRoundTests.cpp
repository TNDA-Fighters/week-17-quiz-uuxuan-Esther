// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingGameMode.h"
#include "Fighting/FightingHealthComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingRoundResultTest,
	"TndaFighter.Fighting.Round.Result", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 結果只看雙方正式成因，HP 快照不得被當作 KO／RingOut 的替代依據。 */
bool FFightingRoundResultTest::RunTest(const FString& Parameters)
{
	using ECause = EFightingKnockOutCause;
	using EReason = EFightingRoundReason;
	using EWinner = EFightingRoundWinner;
	struct FCase { ECause Player; ECause Cpu; EWinner Winner; EReason Reason; bool bDraw; };
	const FCase Cases[] = {
		{ECause::None, ECause::Depleted, EWinner::Player, EReason::KO, false},
		{ECause::Depleted, ECause::None, EWinner::Cpu, EReason::KO, false},
		{ECause::None, ECause::RingOut, EWinner::Player, EReason::RingOut, false},
		{ECause::RingOut, ECause::None, EWinner::Cpu, EReason::RingOut, false},
		{ECause::Depleted, ECause::Depleted, EWinner::None, EReason::DoubleKO, true},
		{ECause::RingOut, ECause::RingOut, EWinner::None, EReason::DoubleRingOut, true},
		{ECause::Depleted, ECause::RingOut, EWinner::None, EReason::MixedKnockout, true},
		{ECause::RingOut, ECause::Depleted, EWinner::None, EReason::MixedKnockout, true}
	};
	for (const FCase& Case : Cases)
	{
		const auto Result = AFightingGameMode::ResolveRoundResult(7, Case.Player, Case.Cpu, 23, 42, true, 0.0);
		TestTrue(TEXT("已有落敗者才產生結果"), Result.bValid);
		TestEqual(TEXT("保留回合"), Result.Round, 7);
		TestEqual(TEXT("勝方身分不依賴處理順序"), Result.Winner, Case.Winner);
		TestEqual(TEXT("原因"), Result.Reason, Case.Reason);
		TestEqual(TEXT("平手"), Result.bDraw, Case.bDraw);
		TestEqual(TEXT("玩家快照不被改寫"), Result.PlayerHealth, 23);
		TestEqual(TEXT("CPU 快照不被改寫"), Result.CpuHealth, 42);
		TestEqual(TEXT("玩家成因"), Result.PlayerCause, Case.Player);
		TestEqual(TEXT("CPU 成因"), Result.CpuCause, Case.Cpu);
	}
	TestFalse(TEXT("只有 HP 歸零不偽造落敗成因"),
		AFightingGameMode::ResolveRoundResult(1, ECause::None, ECause::None, 0, 0).bValid);
	for (const int32 PlayerHealth : {60, 80, 90})
	{
		const auto Result = AFightingGameMode::ResolveRoundResult(8, ECause::None, ECause::None, PlayerHealth, 80, true, -0.25);
		TestTrue(TEXT("到期即有正式結果"), Result.bValid);
		TestEqual(TEXT("到期原因不因角色終態變成 KO"), Result.Reason, EReason::TimeOver);
		TestEqual(TEXT("負剩餘秒夾零"), Result.RemainingSeconds, 0.0);
		TestEqual(TEXT("目前整數 HP 判定"), Result.Winner, PlayerHealth == 80 ? EWinner::None : PlayerHealth > 80 ? EWinner::Player : EWinner::Cpu);
		TestEqual(TEXT("同血才 Draw"), Result.bDraw, PlayerHealth == 80);
		TestEqual(TEXT("1P 成因"), Result.PlayerCause, PlayerHealth < 80 ? ECause::TimeOver : ECause::None);
		TestEqual(TEXT("CPU 成因"), Result.CpuCause, PlayerHealth > 80 ? ECause::TimeOver : ECause::None);
		TestEqual(TEXT("敗北不假扣血"), Result.PlayerHealth, PlayerHealth);
	}
	const auto EarlyKO = AFightingGameMode::ResolveRoundResult(9, ECause::None, ECause::Depleted, 50, 0, false, 12.125);
	TestEqual(TEXT("KO 保存小數剩餘時間"), EarlyKO.RemainingSeconds, 12.125);
	AFightingGameMode* Mode = GetMutableDefault<AFightingGameMode>();
	TestFalse(TEXT("未初始化不可送結算"), Mode->SubmitResolvedRound(1, nullptr));
	TestFalse(TEXT("過期編號不可送結算"), Mode->SubmitResolvedRound(0, nullptr));
	TestFalse(TEXT("拒絕後無假結果"), Mode->GetRoundResult().bValid);
	TestEqual(TEXT("無等待時不冒充倒數"), Mode->GetRoundWaitRemainingSeconds(), -1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingChallengeRulesTest,
	"TndaFighter.Fighting.Round.ChallengeRules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 限時血量戰：出界改平手，時間到改比累計傷害，KO 不變；一般模式完全不受影響；回滿介面把 HP 設回上限。 */
bool FFightingChallengeRulesTest::RunTest(const FString& Parameters)
{
	using ECause = EFightingKnockOutCause;
	using EReason = EFightingRoundReason;
	using EWinner = EFightingRoundWinner;
	using EMode = ETndaChallengeMode;
	auto Resolve = [](ECause Player, ECause Cpu, int32 PlayerHp, int32 CpuHp, bool bExpired)
	{
		return AFightingGameMode::ResolveRoundResult(3, Player, Cpu, PlayerHp, CpuHp, bExpired, 0.0);
	};
	// 單方出界：一般模式出界方輸；挑戰模式平手，原因與成因保留 RingOut。
	for (const bool bPlayerOut : {true, false})
	{
		const auto Base = Resolve(bPlayerOut ? ECause::RingOut : ECause::None, bPlayerOut ? ECause::None : ECause::RingOut, 40, 70, false);
		const auto Normal = AFightingGameMode::ApplyChallengeToRoundResult(Base, EMode::None);
		TestEqual(TEXT("一般模式出界方輸"), Normal.Winner, bPlayerOut ? EWinner::Cpu : EWinner::Player);
		TestFalse(TEXT("一般模式出界不是平手"), Normal.bDraw);
		const auto Challenge = AFightingGameMode::ApplyChallengeToRoundResult(Base, EMode::TimedHpBattle);
		TestTrue(TEXT("挑戰模式出界仍是有效結果"), Challenge.bValid);
		TestTrue(TEXT("挑戰模式出界改平手"), Challenge.bDraw);
		TestEqual(TEXT("挑戰模式出界無勝方"), Challenge.Winner, EWinner::None);
		TestEqual(TEXT("原因保留 RingOut"), Challenge.Reason, EReason::RingOut);
		TestEqual(TEXT("玩家成因保留"), Challenge.PlayerCause, Base.PlayerCause);
		TestEqual(TEXT("CPU 成因保留"), Challenge.CpuCause, Base.CpuCause);
		TestEqual(TEXT("HP 快照不變"), Challenge.PlayerHealth, 40);
	}
	// 雙方出界：兩種模式都是平手。
	const auto DoubleOut = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::RingOut, ECause::RingOut, 50, 50, false), EMode::TimedHpBattle);
	TestTrue(TEXT("雙方出界平手"), DoubleOut.bDraw);
	TestEqual(TEXT("雙方出界原因"), DoubleOut.Reason, EReason::DoubleRingOut);
	// KO 不被挑戰規則改寫（挑戰中實際不會發生，但規則函式必須只動出界）。
	const auto KO = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::None, ECause::Depleted, 30, 0, false), EMode::TimedHpBattle);
	TestEqual(TEXT("KO 勝方不變"), KO.Winner, EWinner::Player);
	TestFalse(TEXT("KO 不是平手"), KO.bDraw);
	// 一般模式時間到仍比 HP，累計傷害不影響。
	const auto NormalTime = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::None, ECause::None, 35, 80, true), EMode::None, 90, 10);
	TestEqual(TEXT("一般模式時間到 HP 多者勝"), NormalTime.Winner, EWinner::Cpu);
	TestEqual(TEXT("一般模式敗方成因 TimeOver"), NormalTime.PlayerCause, ECause::TimeOver);
	// 限時血量戰時間到改比累計傷害：HP 少的一方只要打得多照樣贏（timed-hp-damage-score）。
	const auto TimeWin = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::None, ECause::None, 35, 80, true), EMode::TimedHpBattle, 90, 10);
	TestEqual(TEXT("時間到傷害多者勝"), TimeWin.Winner, EWinner::Player);
	TestFalse(TEXT("傷害不同不是平手"), TimeWin.bDraw);
	TestEqual(TEXT("時間到原因"), TimeWin.Reason, EReason::TimeOver);
	TestEqual(TEXT("敗方成因改為 TimeOver"), TimeWin.CpuCause, ECause::TimeOver);
	TestEqual(TEXT("勝方成因清除"), TimeWin.PlayerCause, ECause::None);
	TestEqual(TEXT("HP 快照保留"), TimeWin.PlayerHealth, 35);
	const auto TimeLose = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::None, ECause::None, 80, 35, true), EMode::TimedHpBattle, 10, 90);
	TestEqual(TEXT("CPU 傷害多則 CPU 勝"), TimeLose.Winner, EWinner::Cpu);
	TestEqual(TEXT("玩家成因 TimeOver"), TimeLose.PlayerCause, ECause::TimeOver);
	TestEqual(TEXT("CPU 成因清除"), TimeLose.CpuCause, ECause::None);
	const auto TimeDraw = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::None, ECause::None, 30, 70, true), EMode::TimedHpBattle, 40, 40);
	TestTrue(TEXT("時間到同傷害平手（HP 不同也一樣）"), TimeDraw.bDraw);
	TestEqual(TEXT("平手無勝方"), TimeDraw.Winner, EWinner::None);
	TestEqual(TEXT("平手雙方成因皆 None"), TimeDraw.PlayerCause, ECause::None);
	TestEqual(TEXT("平手 CPU 成因 None"), TimeDraw.CpuCause, ECause::None);
	const auto ZeroDraw = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::None, ECause::None, 100, 100, true), EMode::TimedHpBattle);
	TestTrue(TEXT("雙方都沒打中平手"), ZeroDraw.bDraw);
	// 出界照舊平手，累計傷害不影響。
	const auto OutWithScore = AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::RingOut, ECause::None, 50, 50, false), EMode::TimedHpBattle, 90, 0);
	TestTrue(TEXT("出界即使傷害領先仍平手"), OutWithScore.bDraw);
	// 尚無結果時不偽造平手。
	TestFalse(TEXT("無結果不變成有效平手"),
		AFightingGameMode::ApplyChallengeToRoundResult(Resolve(ECause::None, ECause::None, 60, 60, false), EMode::TimedHpBattle).bValid);
	// 回滿介面：歸零後先停在 0，以固定速率逐步補滿；中途被打照扣；回合重設清除待回滿。
	TStrongObjectPtr<UFightingHealthComponent> Health(NewObject<UFightingHealthComponent>());
	Health->MaxHealth = 100;
	Health->ResetToMaxHealth();
	Health->ApplyDamage(100);
	TestEqual(TEXT("扣到 0"), Health->CurrentHealth, 0);
	Health->BeginChallengeRefill();
	TestTrue(TEXT("標記待回滿"), Health->IsChallengeRefillPending());
	TestEqual(TEXT("標記當下不回血"), Health->CurrentHealth, 0);
	Health->TickChallengeRefill(0.5f, 1.0f);
	TestEqual(TEXT("1 秒補滿的速率下 0.5 秒回一半"), Health->CurrentHealth, 50);
	Health->ApplyDamage(20);
	TestEqual(TEXT("回滿途中被打照扣"), Health->CurrentHealth, 30);
	Health->TickChallengeRefill(0.7f, 1.0f);
	TestEqual(TEXT("到上限即停止"), Health->CurrentHealth, 100);
	TestFalse(TEXT("回滿後清除待回滿"), Health->IsChallengeRefillPending());
	Health->ApplyDamage(100);
	Health->BeginChallengeRefill();
	Health->ResetToMaxHealth();
	TestFalse(TEXT("回合重設清除待回滿"), Health->IsChallengeRefillPending());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingCrisisBgmRuleTest,
	"TndaFighter.Fighting.Round.CrisisBgm", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 殘血危機 BGM 的門檻純規則（crisis-bgm）：HP ≤ 上限 × 比例才觸發，上限無效時不觸發。 */
bool FFightingCrisisBgmRuleTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("滿血不觸發"), AFightingGameMode::ShouldPlayCrisisBgm(100, 100, 0.2f));
	TestFalse(TEXT("21/100 不觸發"), AFightingGameMode::ShouldPlayCrisisBgm(21, 100, 0.2f));
	TestTrue(TEXT("20/100 恰好觸發"), AFightingGameMode::ShouldPlayCrisisBgm(20, 100, 0.2f));
	TestTrue(TEXT("0/100 觸發"), AFightingGameMode::ShouldPlayCrisisBgm(0, 100, 0.2f));
	TestFalse(TEXT("挑戰 1 半血開局 50/100 不觸發"), AFightingGameMode::ShouldPlayCrisisBgm(50, 100, 0.2f));
	TestTrue(TEXT("上限 50 時 10 恰好觸發"), AFightingGameMode::ShouldPlayCrisisBgm(10, 50, 0.2f));
	TestFalse(TEXT("上限 0 不觸發"), AFightingGameMode::ShouldPlayCrisisBgm(0, 0, 0.2f));
	TestFalse(TEXT("比例 0 只有 0 HP 以下觸發"), AFightingGameMode::ShouldPlayCrisisBgm(1, 100, 0.0f));
	TestTrue(TEXT("比例超過 1 夾成 1"), AFightingGameMode::ShouldPlayCrisisBgm(100, 100, 2.0f));
	return true;
}

#endif
