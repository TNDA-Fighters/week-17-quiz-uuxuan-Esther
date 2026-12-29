// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/Camera/FightingCameraShake.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingCameraShakeTest,
	"TndaFighter.Fighting.Camera.Shake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 不依賴 World：驗證命中震動的啟停、振幅上限（4 cm）、只沿相機右方向、時間到自動結束與新命中從頭開始（hit-push-shake）。 */
bool FFightingCameraShakeTest::RunTest(const FString& Parameters)
{
	constexpr float Amplitude = 4.0f;
	constexpr float Tolerance = 0.001f;
	FFightingCameraShake Shake;
	TestTrue(TEXT("未啟用時偏移為 0"), Shake.GetLocalOffset().IsZero());
	Shake.Tick(0.05f);
	TestTrue(TEXT("未啟用時 Tick 不會開始震動"), Shake.GetLocalOffset().IsZero());

	Shake.Init();
	TestTrue(TEXT("Init 當下（t=0）偏移為 0"), Shake.GetLocalOffset().IsNearlyZero(Tolerance));
	bool bMoved = false;
	float MaxAbs = 0.0f;
	for (int32 Step = 0; Step < 8; ++Step)
	{
		Shake.Tick(1.0f / 120.0f);
		const FVector Offset = Shake.GetLocalOffset();
		// TestEqual 的 double＋容差多載在 UE 5.8 會與 float 版本衝突（C2666），改用 IsNearlyZero。
		TestTrue(TEXT("不沿前後方向移動"), FMath::IsNearlyZero(Offset.X, static_cast<double>(Tolerance)));
		TestTrue(TEXT("不沿上下方向移動"), FMath::IsNearlyZero(Offset.Z, static_cast<double>(Tolerance)));
		MaxAbs = FMath::Max(MaxAbs, static_cast<float>(FMath::Abs(Offset.Y)));
		bMoved |= !FMath::IsNearlyZero(Offset.Y, Tolerance);
	}
	TestTrue(TEXT("震動期間鏡頭確實左右移動"), bMoved);
	TestTrue(TEXT("偏移不超過 4 cm 振幅"), MaxAbs <= Amplitude + Tolerance);
	TestTrue(TEXT("振幅足以看出（大於 1 cm）"), MaxAbs > 1.0f);

	// 累計超過 0.15 秒就自動結束，回到原構圖。
	Shake.Tick(1.0f);
	TestTrue(TEXT("到時長自動結束"), Shake.GetLocalOffset().IsZero());

	// 新命中從頭開始：震到一半再 Init，偏移回到 t=0 的 0。
	Shake.Init();
	Shake.Tick(0.0125f);
	TestFalse(TEXT("重新震動後有偏移"), Shake.GetLocalOffset().IsNearlyZero(Tolerance));
	Shake.Init();
	TestTrue(TEXT("新命中從 0 秒重新開始"), Shake.GetLocalOffset().IsNearlyZero(Tolerance));

	// 負的 DeltaSeconds 視為 0，暫停時停在目前偏移。
	Shake.Tick(0.0125f);
	const FVector Before = Shake.GetLocalOffset();
	Shake.Tick(-1.0f);
	TestTrue(TEXT("負時間不推進"), Shake.GetLocalOffset().Equals(Before, Tolerance));
	Shake.End();
	TestTrue(TEXT("End 後偏移為 0"), Shake.GetLocalOffset().IsZero());
	return true;
}

#endif
