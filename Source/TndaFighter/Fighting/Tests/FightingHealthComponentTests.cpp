// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingHealthComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingHealthComponentTest,
	"TndaFighter.Fighting.Health.ApplyDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 不依賴 World：以 ResetToMaxHealth 取代 BeginPlay 初始化，驗證夾 0、重複扣血、負值與 MaxHealth 下限。 */
bool FFightingHealthComponentTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UFightingHealthComponent> Health(NewObject<UFightingHealthComponent>());
	TestEqual(TEXT("預設上限為 100"), Health->MaxHealth, 100);
	TestEqual(TEXT("初始化前生命值為 0"), Health->CurrentHealth, 0);
	Health->ResetToMaxHealth();
	TestEqual(TEXT("初始化後設滿"), Health->CurrentHealth, 100);
	TestEqual(TEXT("扣 10 回傳實際扣除 10"), Health->ApplyDamage(10), 10);
	TestEqual(TEXT("扣 10 後剩 90"), Health->CurrentHealth, 90);
	TestEqual(TEXT("扣 0 合法且不改變生命值"), Health->ApplyDamage(0), 0);
	TestEqual(TEXT("扣 0 後仍為 90"), Health->CurrentHealth, 90);
	TestEqual(TEXT("負值不回血"), Health->ApplyDamage(-5), 0);
	TestEqual(TEXT("負值後仍為 90"), Health->CurrentHealth, 90);
	TestEqual(TEXT("超過剩餘只扣到 0 並回傳剩餘量"), Health->ApplyDamage(500), 90);
	TestEqual(TEXT("夾在 0"), Health->CurrentHealth, 0);
	TestEqual(TEXT("歸零後再扣回傳 0"), Health->ApplyDamage(10), 0);
	TestEqual(TEXT("歸零後不會變負"), Health->CurrentHealth, 0);
	Health->MaxHealth = 0;
	Health->ResetToMaxHealth();
	TestEqual(TEXT("MaxHealth 下限修正為 1"), Health->MaxHealth, 1);
	TestEqual(TEXT("下限修正後生命值為 1"), Health->CurrentHealth, 1);
	Health->MaxHealth = 30;
	Health->ResetToMaxHealth();
	TestEqual(TEXT("重設採用新的上限"), Health->CurrentHealth, 30);
	TestEqual(TEXT("剛好扣到 0 時回傳完整扣除量"), Health->ApplyDamage(30), 30);
	TestEqual(TEXT("剛好扣到 0"), Health->CurrentHealth, 0);
	return true;
}

#endif
