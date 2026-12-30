// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingBattleHUD.h"
#include "Fighting/FightingHUDState.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingHUDTimeTest,
	"TndaFighter.Fighting.HUD.Centiseconds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 向上取整不能提早到零；以邊界兩側與有效設定值驗證公開展示轉換。 */
bool FFightingHUDTimeTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("完整預設時間"), FFightingHUDState::ToCentiseconds(60.0), 6000);
	TestEqual(TEXT("到期才零"), FFightingHUDState::ToCentiseconds(0.0), 0);
	TestEqual(TEXT("極小正值仍一格"), FFightingHUDState::ToCentiseconds(0.000001), 1);
	TestEqual(TEXT("百分秒邊界前"), FFightingHUDState::ToCentiseconds(0.009999), 1);
	TestEqual(TEXT("百分秒整點"), FFightingHUDState::ToCentiseconds(0.01), 1);
	TestEqual(TEXT("百分秒邊界後"), FFightingHUDState::ToCentiseconds(0.010001), 2);
	TestEqual(TEXT("跨秒取整"), FFightingHUDState::ToCentiseconds(1.000001), 101);
	TestEqual(TEXT("設定小數時間"), FFightingHUDState::ToCentiseconds(2.345), 235);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingHealthFeedbackTest,
	"TndaFighter.Fighting.HUD.HealthFeedback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 血條受擊震動與低血量警示的純規則（healthbar-feedback）：>15% 震動、≤15% 警示，震動從原位開始並衰減回原位。 */
bool FFightingHealthFeedbackTest::RunTest(const FString& Parameters)
{
	constexpr float Ratio = 0.15f;
	TestTrue(TEXT("50% 下降會震"), UFightingBattleHUD::ShouldShakeHealthBar(true, 0.5f, Ratio));
	TestTrue(TEXT("16% 下降會震"), UFightingBattleHUD::ShouldShakeHealthBar(true, 0.16f, Ratio));
	TestFalse(TEXT("15% 下降不震（改警示）"), UFightingBattleHUD::ShouldShakeHealthBar(true, 0.15f, Ratio));
	TestFalse(TEXT("5% 下降不震"), UFightingBattleHUD::ShouldShakeHealthBar(true, 0.05f, Ratio));
	TestFalse(TEXT("非下降（上升、立即同步）不震"), UFightingBattleHUD::ShouldShakeHealthBar(false, 0.5f, Ratio));
	TestTrue(TEXT("15% 為警示"), UFightingBattleHUD::IsLowHealth(0.15f, Ratio));
	TestTrue(TEXT("0% 為警示"), UFightingBattleHUD::IsLowHealth(0.0f, Ratio));
	TestFalse(TEXT("16% 不是警示"), UFightingBattleHUD::IsLowHealth(0.16f, Ratio));
	TestFalse(TEXT("挑戰 1 半血開局不是警示"), UFightingBattleHUD::IsLowHealth(0.5f, Ratio));

	constexpr float Duration = 0.25f;
	constexpr float Amplitude = 8.0f;
	constexpr float Frequency = 30.0f;
	TestTrue(TEXT("t=0 在原位"), FMath::IsNearlyZero(UFightingBattleHUD::EvaluateHealthShakeOffset(0.0f, Duration, Amplitude, Frequency)));
	TestTrue(TEXT("到時長回原位"), FMath::IsNearlyZero(UFightingBattleHUD::EvaluateHealthShakeOffset(Duration, Duration, Amplitude, Frequency)));
	TestTrue(TEXT("未震動（t<0）為 0"), FMath::IsNearlyZero(UFightingBattleHUD::EvaluateHealthShakeOffset(-1.0f, Duration, Amplitude, Frequency)));
	// 四分之一週期 t = 1/(4f)，sin = 1，振幅只衰減一點。
	const float QuarterTime = 1.0f / (4.0f * Frequency);
	const float Quarter = UFightingBattleHUD::EvaluateHealthShakeOffset(QuarterTime, Duration, Amplitude, Frequency);
	TestTrue(TEXT("四分之一週期接近振幅"), FMath::IsNearlyEqual(Quarter, Amplitude * (1.0f - QuarterTime / Duration), 0.01f));
	bool bWithin = true;
	for (int32 Step = 0; Step <= 50; ++Step)
	{
		bWithin &= FMath::Abs(UFightingBattleHUD::EvaluateHealthShakeOffset(Duration * Step / 50.0f, Duration, Amplitude, Frequency)) <= Amplitude + KINDA_SMALL_NUMBER;
	}
	TestTrue(TEXT("偏移不超過振幅"), bWithin);
	return true;
}

#endif
