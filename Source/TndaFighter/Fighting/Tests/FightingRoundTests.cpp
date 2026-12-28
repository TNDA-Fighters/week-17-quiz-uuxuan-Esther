// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingGameMode.h"
#include "Misc/AutomationTest.h"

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

#endif
