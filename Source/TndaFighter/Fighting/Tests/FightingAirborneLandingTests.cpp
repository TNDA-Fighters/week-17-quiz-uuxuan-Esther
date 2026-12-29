// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingCharacter.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingAirborneLandingPredictionTest,
	"TndaFighter.Fighting.Airborne.LandingPrediction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 不依賴 World：驗證預判落點縮放的純規則（landing-prediction）。接觸距離取 70 cm，上下限 0.5～1.6。 */
bool FFightingAirborneLandingPredictionTest::RunTest(const FString& Parameters)
{
	constexpr float Contact = 70.0f;
	constexpr float MinScale = 0.5f;
	constexpr float MaxScale = 1.6f;
	constexpr float Tolerance = 0.001f;
	const auto Scale = [=](float FinalDistance, float Along, float Lateral)
	{
		return AFightingCharacter::ResolveAirborneLandingScale(FinalDistance, Along, Lateral, Contact, MinScale, MaxScale);
	};

	// 落點本來就不重疊：不調整。
	TestEqual(TEXT("對手在落點前方夠遠不調整"), Scale(200.0f, 100.0f, 0.0f), 1.0f, Tolerance);
	TestEqual(TEXT("對手在落點後方夠遠不調整"), Scale(200.0f, 300.0f, 0.0f), 1.0f, Tolerance);
	TestEqual(TEXT("恰好接觸距離不調整"), Scale(200.0f, 130.0f, 0.0f), 1.0f, Tolerance);

	// 已越過對手投影：延伸到對手另一側，恰好相距接觸距離。
	TestEqual(TEXT("越過側延伸 160+70=230"), Scale(200.0f, 160.0f, 0.0f), 230.0f / 200.0f, Tolerance);
	TestEqual(TEXT("落點與對手重合視為越過並延伸"), Scale(200.0f, 200.0f, 0.0f), 270.0f / 200.0f, Tolerance);

	// 還沒越過對手投影：縮短到對手前方。
	TestEqual(TEXT("未越過側縮短 230-70=160"), Scale(200.0f, 230.0f, 0.0f), 160.0f / 200.0f, Tolerance);

	// 橫向距離：已錯開不調整；部分錯開時所需距離變短（sqrt(70²-42²)=56）。
	TestEqual(TEXT("橫向已錯開不調整"), Scale(200.0f, 190.0f, 80.0f), 1.0f, Tolerance);
	TestEqual(TEXT("橫向在另一側同樣不調整"), Scale(200.0f, 190.0f, -80.0f), 1.0f, Tolerance);
	TestEqual(TEXT("部分錯開延伸 180+56=236"), Scale(200.0f, 180.0f, 42.0f), 236.0f / 200.0f, Tolerance);

	// 上下限。
	TestEqual(TEXT("延伸超過上限夾在 1.6"), Scale(100.0f, 90.0f, 0.0f), MaxScale, Tolerance);
	TestEqual(TEXT("縮短低於下限夾在 0.5"), Scale(100.0f, 110.0f, 0.0f), MinScale, Tolerance);
	TestEqual(TEXT("縮短到 0 以下改取另一側（再夾上限）"), Scale(50.0f, 60.0f, 0.0f), MaxScale, Tolerance);

	// 沒有水平距離或接觸距離無效：不調整。
	TestEqual(TEXT("水平距離 0 不調整"), Scale(0.0f, 0.0f, 0.0f), 1.0f, Tolerance);
	TestEqual(TEXT("接觸距離 0 不調整"),
		AFightingCharacter::ResolveAirborneLandingScale(200.0f, 200.0f, 0.0f, 0.0f, MinScale, MaxScale), 1.0f, Tolerance);
	return true;
}

#endif
