// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingCharacter.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingFrameAdvantageRuleTest, "TndaFighter.Fighting.Combat.FrameAdvantageRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** Week 11 幀優勢與命中分類的純規則；不建立 World，只驗證分類矩陣、定案時機、正負號與四捨五入。 */
bool FFightingFrameAdvantageRuleTest::RunTest(const FString& Parameters)
{
	using EClass = EFightingHitClassification;
	using EPhase = EFightingAttackPhase;
	const auto Classify = [](bool bAttacking, EPhase Phase, bool bRecovered) { return AFightingCharacter::ClassifyHit(bAttacking, Phase, bRecovered); };

	// 受擊方不在 Attacking（待機、防禦、硬直）不分類；連段第二擊起受擊方已在 Hitstun，因此只有第一擊帶分類。
	TestTrue(TEXT("受擊方不在攻擊中不分類"), Classify(false, EPhase::Idle, false) == EClass::None);
	TestTrue(TEXT("受擊方不在攻擊中即使曾被對方攻擊也不分類"), Classify(false, EPhase::Idle, true) == EClass::None);
	TestTrue(TEXT("Startup 被打是破招"), Classify(true, EPhase::Startup, false) == EClass::CounterHit);
	TestTrue(TEXT("Active 被打是破招"), Classify(true, EPhase::Active, false) == EClass::CounterHit);
	TestTrue(TEXT("剛從對方攻擊恢復的防禦方打中 Startup 是截擊"), Classify(true, EPhase::Startup, true) == EClass::Interrupt);
	TestTrue(TEXT("剛從對方攻擊恢復的防禦方打中 Active 是截擊"), Classify(true, EPhase::Active, true) == EClass::Interrupt);
	TestTrue(TEXT("Link 被打是確反"), Classify(true, EPhase::Link, false) == EClass::Punish);
	TestTrue(TEXT("Recovery 被打是確反"), Classify(true, EPhase::Recovery, false) == EClass::Punish);
	TestTrue(TEXT("確反不因命中方身分改稱截擊"), Classify(true, EPhase::Recovery, true) == EClass::Punish);
	TestTrue(TEXT("攻擊中但階段為 Idle 的異常狀態不分類"), Classify(true, EPhase::Idle, false) == EClass::None);

	constexpr float Frame = 1.0f / 60.0f;
	int32 Frames = 99;
	TestFalse(TEXT("雙方都未恢復（連段中）不定案"), AFightingCharacter::ResolveFrameAdvantage(false, false, 5 * Frame, 5 * Frame, Frames));
	TestEqual(TEXT("未定案輸出 0"), Frames, 0);
	TestTrue(TEXT("攻擊方先恢復定案"), AFightingCharacter::ResolveFrameAdvantage(true, false, 0.0f, 3 * Frame, Frames));
	TestEqual(TEXT("攻擊方先恢復取受擊方剩餘硬直 +3"), Frames, 3);
	TestTrue(TEXT("受擊方先恢復定案"), AFightingCharacter::ResolveFrameAdvantage(false, true, 10 * Frame, 0.0f, Frames));
	TestEqual(TEXT("受擊方先恢復取攻擊方剩餘時間 -10"), Frames, -10);
	TestTrue(TEXT("同時恢復定案"), AFightingCharacter::ResolveFrameAdvantage(true, true, 0.0f, 0.0f, Frames));
	TestEqual(TEXT("同時恢復為 0"), Frames, 0);
	TestTrue(TEXT("小數幀四捨五入"), AFightingCharacter::ResolveFrameAdvantage(true, false, 0.0f, 2.6f * Frame, Frames));
	TestEqual(TEXT("2.6 幀進位為 3"), Frames, 3);
	TestTrue(TEXT("小數幀四捨五入（負值）"), AFightingCharacter::ResolveFrameAdvantage(false, true, 2.4f * Frame, 0.0f, Frames));
	TestEqual(TEXT("-2.4 幀取 -2"), Frames, -2);

	TestEqual(TEXT("秒數換算設計幀"), AFightingCharacter::SecondsToDesignFrames(17 * Frame), 17);
	TestEqual(TEXT("負秒數視為 0 幀"), AFightingCharacter::SecondsToDesignFrames(-1.0f), 0);
	return true;
}

#endif
