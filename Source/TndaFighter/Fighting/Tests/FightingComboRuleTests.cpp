// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingCharacter.h"
#include "Fighting/FightingComboSettings.h"
#include "Misc/AutomationTest.h"

/*
 * Week 12 連段傷害遞減與破招獎勵的純規則測試。
 *
 * 所有案例都把參數明確傳進純函式，不讀 Project Settings 的現值：企劃日後調整 DefaultGame.ini 不會讓測試失敗，
 * 測試只鎖定「公式與邊界行為」。實際命中流程（TryApplyHit、硬直計時器、`ComboDamage` Log）在 PIE 手動打連段驗收。
 * 第十七週實作測驗（combo-scaling-counter）由 Week 12 作業原樣移植。
 */

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingComboCountRuleTest,
	"TndaFighter.Fighting.Combat.ComboRule.HitCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 連段擊數：命中當下仍在 Hitstun 才延續；只有離開 Hitstun 的轉移才結束連段。 */
bool FFightingComboCountRuleTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("不在 Hitstun 被打中是第一擊"), AFightingCharacter::ResolveComboHitCount(false, 0), 1);
	TestEqual(TEXT("不在 Hitstun 時舊擊數不延續（連段已結束）"), AFightingCharacter::ResolveComboHitCount(false, 5), 1);
	TestEqual(TEXT("Hitstun 中被打中延續為第 2 擊"), AFightingCharacter::ResolveComboHitCount(true, 1), 2);
	TestEqual(TEXT("Hitstun 中被打中延續為第 3 擊"), AFightingCharacter::ResolveComboHitCount(true, 2), 3);
	TestEqual(TEXT("Hitstun 但擊數為 0 的異常狀態保守視為第一擊"), AFightingCharacter::ResolveComboHitCount(true, 0), 1);

	using EState = ECombatState;
	TestTrue(TEXT("Hitstun 恢復為 Neutral 結束連段"), AFightingCharacter::ShouldEndCombo(EState::Hitstun, EState::Neutral));
	TestTrue(TEXT("Hitstun 恢復為 Defending 結束連段"), AFightingCharacter::ShouldEndCombo(EState::Hitstun, EState::Defending));
	TestTrue(TEXT("Hitstun 轉為 Blockstun（防禦成功）結束連段"), AFightingCharacter::ShouldEndCombo(EState::Hitstun, EState::Blockstun));
	TestTrue(TEXT("Hitstun 轉為 KnockedOut（被擊倒）結束連段"), AFightingCharacter::ShouldEndCombo(EState::Hitstun, EState::KnockedOut));
	TestFalse(TEXT("Hitstun 重新起算不結束連段"), AFightingCharacter::ShouldEndCombo(EState::Hitstun, EState::Hitstun));
	TestFalse(TEXT("不是從 Hitstun 離開的轉移與連段無關"), AFightingCharacter::ShouldEndCombo(EState::Neutral, EState::Attacking));
	TestFalse(TEXT("Blockstun 恢復與連段無關"), AFightingCharacter::ShouldEndCombo(EState::Blockstun, EState::Neutral));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingComboScaleRuleTest,
	"TndaFighter.Fighting.Combat.ComboRule.Scaling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 連段倍率與整數化：第一擊全額、逐擊遞減、下限、小數處理、至少扣 1、原始 0 維持 0。 */
bool FFightingComboScaleRuleTest::RunTest(const FString& Parameters)
{
	auto Near = [](float A, float B) { return FMath::IsNearlyEqual(A, B, 1.e-5f); };

	// Step 0.1、Floor 0.3：與目前專案設定相同的一組，但以參數傳入，不依賴 ini。
	TestTrue(TEXT("第一擊固定 100%"), Near(AFightingCharacter::ResolveComboScale(1, 0.1f, 0.3f), 1.0f));
	TestTrue(TEXT("擊數 0（不在連段）視為全額"), Near(AFightingCharacter::ResolveComboScale(0, 0.1f, 0.3f), 1.0f));
	TestTrue(TEXT("第 2 擊 90%"), Near(AFightingCharacter::ResolveComboScale(2, 0.1f, 0.3f), 0.9f));
	TestTrue(TEXT("第 3 擊 80%"), Near(AFightingCharacter::ResolveComboScale(3, 0.1f, 0.3f), 0.8f));
	TestTrue(TEXT("第 8 擊碰到下限 30%"), Near(AFightingCharacter::ResolveComboScale(8, 0.1f, 0.3f), 0.3f));
	TestTrue(TEXT("超長連段維持下限"), Near(AFightingCharacter::ResolveComboScale(20, 0.1f, 0.3f), 0.3f));
	TestTrue(TEXT("下限高於遞減值時取下限"), Near(AFightingCharacter::ResolveComboScale(3, 0.3f, 0.6f), 0.6f));
	TestTrue(TEXT("Step 0 等於不遞減"), Near(AFightingCharacter::ResolveComboScale(5, 0.0f, 0.3f), 1.0f));
	TestTrue(TEXT("Floor 1 等於關閉遞減"), Near(AFightingCharacter::ResolveComboScale(5, 0.1f, 1.0f), 1.0f));
	// ini 可被手改成超出範圍的值；先夾回 [0, 1]，不會出現負倍率或放大。
	TestTrue(TEXT("Step 超過 1 夾成 1、Floor 負值夾成 0"), Near(AFightingCharacter::ResolveComboScale(2, 2.0f, -1.0f), 0.0f));
	TestTrue(TEXT("Floor 超過 1 夾成 1"), Near(AFightingCharacter::ResolveComboScale(3, 0.1f, 1.5f), 1.0f));

	using ERounding = EFightingDamageRounding;
	TestEqual(TEXT("倍率 1 不改變傷害"), AFightingCharacter::ResolveScaledDamage(10, 1.0f, ERounding::Round), 10);
	TestEqual(TEXT("20 × 0.9 = 18（Round）"), AFightingCharacter::ResolveScaledDamage(20, 0.9f, ERounding::Round), 18);
	// 0.9f、0.8f 無法以 float 精確表示：沒有容差時 Floor 會得到 17、Ceil 會得到 9。
	TestEqual(TEXT("20 × 0.9 的浮點誤差不讓 Floor 少捨一位"), AFightingCharacter::ResolveScaledDamage(20, 0.9f, ERounding::Floor), 18);
	TestEqual(TEXT("10 × 0.8 的浮點誤差不讓 Ceil 多進一位"), AFightingCharacter::ResolveScaledDamage(10, 0.8f, ERounding::Ceil), 8);
	TestEqual(TEXT("13.4 四捨五入為 13"), AFightingCharacter::ResolveScaledDamage(20, 0.67f, ERounding::Round), 13);
	TestEqual(TEXT("13.4 無條件捨去為 13"), AFightingCharacter::ResolveScaledDamage(20, 0.67f, ERounding::Floor), 13);
	TestEqual(TEXT("13.4 無條件進位為 14"), AFightingCharacter::ResolveScaledDamage(20, 0.67f, ERounding::Ceil), 14);
	TestEqual(TEXT("倍率 0 仍至少扣 1"), AFightingCharacter::ResolveScaledDamage(10, 0.0f, ERounding::Round), 1);
	TestEqual(TEXT("捨去後為 0 仍至少扣 1"), AFightingCharacter::ResolveScaledDamage(1, 0.3f, ERounding::Floor), 1);
	TestEqual(TEXT("原始傷害 0 維持 0（命中但不扣血）"), AFightingCharacter::ResolveScaledDamage(0, 1.2f, ERounding::Round), 0);
	TestEqual(TEXT("負的原始傷害視為 0"), AFightingCharacter::ResolveScaledDamage(-5, 1.0f, ERounding::Round), 0);
	TestEqual(TEXT("破招倍率 1.2 讓 10 變成 12"), AFightingCharacter::ResolveScaledDamage(10, 1.2f, ERounding::Round), 12);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingCounterHitRuleTest,
	"TndaFighter.Fighting.Combat.ComboRule.CounterHit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 破招獎勵：只有 CounterHit 加傷害與硬直；截擊與確反維持原結果；原本不硬直的招式不會因破招產生硬直。 */
bool FFightingCounterHitRuleTest::RunTest(const FString& Parameters)
{
	using EClass = EFightingHitClassification;
	auto Near = [](float A, float B) { return FMath::IsNearlyEqual(A, B, 1.e-5f); };

	TestTrue(TEXT("破招套用傷害倍率"), Near(AFightingCharacter::ResolveCounterHitDamageMultiplier(EClass::CounterHit, 1.2f), 1.2f));
	TestTrue(TEXT("截擊維持原傷害"), Near(AFightingCharacter::ResolveCounterHitDamageMultiplier(EClass::Interrupt, 1.2f), 1.0f));
	TestTrue(TEXT("確反維持原傷害"), Near(AFightingCharacter::ResolveCounterHitDamageMultiplier(EClass::Punish, 1.2f), 1.0f));
	TestTrue(TEXT("未分類命中維持原傷害"), Near(AFightingCharacter::ResolveCounterHitDamageMultiplier(EClass::None, 1.2f), 1.0f));
	TestTrue(TEXT("破招倍率低於 1 時夾成 1，不會變弱"), Near(AFightingCharacter::ResolveCounterHitDamageMultiplier(EClass::CounterHit, 0.5f), 1.0f));

	TestEqual(TEXT("破招在 Damage 表硬直上加幀"), AFightingCharacter::ResolveHitstunFrames(29, EClass::CounterHit, 4), 33);
	TestEqual(TEXT("截擊維持原硬直"), AFightingCharacter::ResolveHitstunFrames(29, EClass::Interrupt, 4), 29);
	TestEqual(TEXT("確反維持原硬直"), AFightingCharacter::ResolveHitstunFrames(29, EClass::Punish, 4), 29);
	TestEqual(TEXT("未分類命中維持原硬直"), AFightingCharacter::ResolveHitstunFrames(29, EClass::None, 4), 29);
	TestEqual(TEXT("原本不硬直的招式破招也不硬直"), AFightingCharacter::ResolveHitstunFrames(0, EClass::CounterHit, 4), 0);
	TestEqual(TEXT("負的加成幀視為 0"), AFightingCharacter::ResolveHitstunFrames(29, EClass::CounterHit, -3), 29);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingComboSettingsTest,
	"TndaFighter.Fighting.Combat.ComboRule.Settings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 參數外調：Project Settings 的 CDO 可取得，且目前保存值落在各屬性的合法範圍內（不檢查具體數值，企劃可自由調整）。 */
bool FFightingComboSettingsTest::RunTest(const FString& Parameters)
{
	const UFightingComboSettings* Settings = UFightingComboSettings::Get();
	if (!TestNotNull(TEXT("UFightingComboSettings CDO 存在"), Settings))
	{
		return false;
	}
	TestTrue(TEXT("ComboScalingStep 在 0～1"), Settings->ComboScalingStep >= 0.0f && Settings->ComboScalingStep <= 1.0f);
	TestTrue(TEXT("ComboScalingFloor 在 0～1"), Settings->ComboScalingFloor >= 0.0f && Settings->ComboScalingFloor <= 1.0f);
	TestTrue(TEXT("CounterHitDamageMultiplier 不小於 1"), Settings->CounterHitDamageMultiplier >= 1.0f);
	TestTrue(TEXT("CounterHitBonusHitstunFrames 不小於 0"), Settings->CounterHitBonusHitstunFrames >= 0);
	return true;
}

#endif
