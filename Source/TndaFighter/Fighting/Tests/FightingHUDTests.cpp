// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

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

#endif
