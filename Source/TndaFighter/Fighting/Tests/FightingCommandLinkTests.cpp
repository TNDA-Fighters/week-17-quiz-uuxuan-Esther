// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingCommandLink.h"
#include "Misc/AutomationTest.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingCommandBufferTest, "TndaFighter.Fighting.CommandLink.Buffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 以遊戲時間輸入驗證可觀察契約；不模擬下一招 Row 或引擎 Timer。 */
bool FFightingCommandBufferTest::RunTest(const FString& Parameters)
{
	FFightingCommandBuffer Buffer;
	TestFalse(TEXT("空預約無效"), Buffer.IsPending(1.0));
	TestTrue(TEXT("有效 Y 可預約"), Buffer.Submit(TEXT("Y"), {6}, 1.0, true));
	const uint64 OldGeneration = Buffer.Generation;
	TestTrue(TEXT("小於半秒有效"), Buffer.IsPending(1.499999));
	TestFalse(TEXT("等於半秒過期"), Buffer.IsPending(1.5));
	TestFalse(TEXT("無效 X 不覆寫"), Buffer.Submit(TEXT("X"), {4}, 1.1, false));
	TestEqual(TEXT("保持 Y"), Buffer.Attack, FName(TEXT("Y")));
	TestEqual(TEXT("保持按下時方向"), Buffer.Directions, TArray<int32>({6}));
	TestEqual(TEXT("無效 X 不延長期限"), Buffer.SubmittedAt, 1.0);
	TestTrue(TEXT("新有效 Y 覆寫"), Buffer.Submit(TEXT("Y"), {4}, 1.2, true));
	Buffer.Expire(OldGeneration, 1.6);
	TestTrue(TEXT("舊 Timer 不清新預約"), Buffer.IsPending(1.6));
	Buffer.Expire(Buffer.Generation, 1.6);
	TestTrue(TEXT("提前 Timer 不清預約"), Buffer.IsPending(1.6));
	Buffer.Expire(Buffer.Generation, 1.7);
	TestTrue(TEXT("期限到達自動清空語意"), Buffer.Attack.IsNone());
	Buffer.Submit(TEXT("Y"), {}, 2.0, true);
	TestFalse(TEXT("過期後無效輸入不復活"), Buffer.Submit(TEXT("X"), {}, 2.5, false));
	TestTrue(TEXT("無效輸入清除已過期資料"), Buffer.Attack.IsNone());
	Buffer.Submit(TEXT("Y"), {}, 3.0, true);
	Buffer.Clear();
	Buffer.Clear();
	TestFalse(TEXT("共用清除可重複呼叫"), Buffer.IsPending(3.1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingAttackTimingTest, "TndaFighter.Fighting.CommandLink.Timing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 測試時間是獨立 fixture；正式角色資料由第三批的 Montage 通知讀入。 */
bool FFightingAttackTimingTest::RunTest(const FString& Parameters)
{
	FFightingAttackTiming Timing{0.2f, 0.3f, 0.5f, 0.6f, 0.8f, 1.0f};
	// 位置聚合只填前六個秒數欄；ReadMontage 讀到三種 Link 標記時才會設這個旗標，fixture 自行補上。
	Timing.bHasLinkMarkers = true;
	TestTrue(TEXT("合法時間軸"), Timing.IsValid());
	TestFalse(TEXT("Preorder 前拒絕"), Timing.CanPreorder(0.199f));
	TestTrue(TEXT("Preorder 起可預約"), Timing.CanPreorder(0.2f));
	TestEqual(TEXT("Damage 前 Startup"), Timing.PhaseAt(0.299f), EFightingAttackPhase::Startup);
	TestEqual(TEXT("Damage 起 Active"), Timing.PhaseAt(0.3f), EFightingAttackPhase::Active);
	TestEqual(TEXT("Damage 結束為 Link"), Timing.PhaseAt(0.5f), EFightingAttackPhase::Link);
	TestFalse(TEXT("Link 前段不可接"), Timing.CanLink(0.599f));
	TestTrue(TEXT("Enable 起可接"), Timing.CanLink(0.6f));
	TestFalse(TEXT("Disable 起拒絕"), Timing.CanLink(0.8f));
	TestFalse(TEXT("Disable 起不收預約"), Timing.CanPreorder(0.8f));
	TestEqual(TEXT("Disable 起 Recovery"), Timing.PhaseAt(0.8f), EFightingAttackPhase::Recovery);
	TestFalse(TEXT("跨完整窗口不可補接"), Timing.CanLink(0.9f));
	// 固定步進下位置可能只差浮點誤差就到邊界；差距在容差內視為已到達，差 1ms 仍未到達。
	constexpr float Noise = 1.0e-6f;
	TestEqual(TEXT("Damage 前浮點誤差視為 Active"), Timing.PhaseAt(0.3f - Noise), EFightingAttackPhase::Active);
	TestEqual(TEXT("Damage 結束前浮點誤差視為 Link"), Timing.PhaseAt(0.5f - Noise), EFightingAttackPhase::Link);
	TestEqual(TEXT("Disable 前浮點誤差視為 Recovery"), Timing.PhaseAt(0.8f - Noise), EFightingAttackPhase::Recovery);
	TestTrue(TEXT("Preorder 前浮點誤差可預約"), Timing.CanPreorder(0.2f - Noise));
	TestTrue(TEXT("Enable 前浮點誤差可接"), Timing.CanLink(0.6f - Noise));
	TestFalse(TEXT("Disable 前浮點誤差已關窗"), Timing.CanLink(0.8f - Noise));
	TestTrue(TEXT("容差遠小於一幀"), FFightingAttackTiming::BoundaryTolerance < 0.001f);
	TestFalse(TEXT("缺時間資料不開窗"), FFightingAttackTiming().IsValid());
	FFightingAttackTiming Invalid = Timing;
	Invalid.Enable = Invalid.Disable;
	TestFalse(TEXT("零長窗口不合法"), Invalid.IsValid());
	Invalid = Timing;
	Invalid.Disable = std::numeric_limits<float>::infinity();
	TestFalse(TEXT("非有限時間不合法"), Invalid.IsValid());
	return true;
}

#endif
