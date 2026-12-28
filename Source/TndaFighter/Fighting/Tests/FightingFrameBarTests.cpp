// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingFrameBar.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingFrameBarTest, "TndaFighter.Fighting.Debug.FrameBar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** Week 11 Frame Bar 的純邏輯：格子分類、顏色、接招窗口標記、寬度伸縮與共用時間軸紀錄。 */
bool FFightingFrameBarTest::RunTest(const FString& Parameters)
{
	using ECell = EFightingFrameBarCell;
	using namespace FightingFrameBar;
	TestTrue(TEXT("Startup 為發生格"), ClassifyCell(ECombatState::Attacking, EFightingAttackPhase::Startup, false) == ECell::Startup);
	TestTrue(TEXT("Active 為判定格"), ClassifyCell(ECombatState::Attacking, EFightingAttackPhase::Active, false) == ECell::Active);
	TestTrue(TEXT("Link 窗口外為後搖"), ClassifyCell(ECombatState::Attacking, EFightingAttackPhase::Link, false) == ECell::Recovery);
	TestTrue(TEXT("Link 窗口內為接招窗口"), ClassifyCell(ECombatState::Attacking, EFightingAttackPhase::Link, true) == ECell::LinkWindow);
	TestTrue(TEXT("Recovery 為後搖"), ClassifyCell(ECombatState::Attacking, EFightingAttackPhase::Recovery, false) == ECell::Recovery);
	TestTrue(TEXT("Hitstun"), ClassifyCell(ECombatState::Hitstun, EFightingAttackPhase::Idle, false) == ECell::Hitstun);
	TestTrue(TEXT("Blockstun"), ClassifyCell(ECombatState::Blockstun, EFightingAttackPhase::Idle, false) == ECell::Blockstun);
	TestTrue(TEXT("待機為空格"), ClassifyCell(ECombatState::Neutral, EFightingAttackPhase::Idle, false) == ECell::Idle);
	TestTrue(TEXT("防禦狀態為空格"), ClassifyCell(ECombatState::Defending, EFightingAttackPhase::Idle, false) == ECell::Idle);
	TestTrue(TEXT("終態為空格"), ClassifyCell(ECombatState::KnockedOut, EFightingAttackPhase::Idle, false) == ECell::Idle);

	TestTrue(TEXT("Startup 綠"), CellColor(ECell::Startup).G > CellColor(ECell::Startup).R);
	TestTrue(TEXT("Active 紅"), CellColor(ECell::Active).R > CellColor(ECell::Active).G);
	TestTrue(TEXT("接招窗口與後搖同為黃色"), CellColor(ECell::LinkWindow) == CellColor(ECell::Recovery));
	TestTrue(TEXT("只有接招窗口帶標記"), HasLinkMarker(ECell::LinkWindow) && !HasLinkMarker(ECell::Recovery) && !HasLinkMarker(ECell::Active));
	TestTrue(TEXT("Hitstun 與 Blockstun 以深淺區分"), CellColor(ECell::Hitstun) != CellColor(ECell::Blockstun));
	TestTrue(TEXT("硬直為紫色（藍紅都高於綠）"), CellColor(ECell::Hitstun).B > CellColor(ECell::Hitstun).G && CellColor(ECell::Blockstun).B > CellColor(ECell::Blockstun).G);

	TestEqual(TEXT("格數少時用最大格寬"), CellWidth(18, 240.0f, 8.0f), 8.0f);
	TestEqual(TEXT("格數多時縮窄塞進總寬"), CellWidth(60, 240.0f, 8.0f), 4.0f);
	TestEqual(TEXT("沒有格子時回傳最大格寬"), CellWidth(0, 240.0f, 8.0f), 8.0f);

	constexpr double Frame = 1.0 / 60.0;
	FFightingFrameBarRecorder Recorder;
	Recorder.Sample(0.0, 0.0 - Frame, ECell::Idle, ECell::Idle, true);
	TestFalse(TEXT("雙方都可行動不開始記錄"), Recorder.IsRecording());
	TestEqual(TEXT("沒有格子"), Recorder.NumFrames(), 0);
	Recorder.Sample(1.0, 1.0 - Frame, ECell::Startup, ECell::Idle, false);
	TestTrue(TEXT("任一方離開可行動開始序列"), Recorder.IsRecording());
	TestEqual(TEXT("序列起點取上一個 Tick（起手當幀）"), Recorder.GetSequenceStartTime(), 1.0 - Frame);
	TestEqual(TEXT("第一次取樣補上起手當幀，共兩格"), Recorder.NumFrames(), 2);
	Recorder.Sample(1.0 + Frame, 1.0 + Frame - Frame, ECell::Startup, ECell::Idle, false);
	TestEqual(TEXT("每幀一格"), Recorder.NumFrames(), 3);
	Recorder.Sample(1.0 + 3 * Frame, 1.0 + 3 * Frame - Frame, ECell::Active, ECell::Blockstun, false);
	TestEqual(TEXT("長幀跨兩幀時補滿格子"), Recorder.NumFrames(), 5);
	TestTrue(TEXT("補的格子沿用本次取樣類別"), Recorder.GetTrack(0)[3] == ECell::Active && Recorder.GetTrack(1)[3] == ECell::Blockstun);
	TestTrue(TEXT("雙方時間軸長度一致"), Recorder.GetTrack(0).Num() == Recorder.GetTrack(1).Num());
	Recorder.Sample(1.0 + 4 * Frame, 1.0 + 4 * Frame - Frame, ECell::Idle, ECell::Idle, true);
	TestFalse(TEXT("雙方都可行動結束序列"), Recorder.IsRecording());
	TestEqual(TEXT("結束時不追加空格"), Recorder.NumFrames(), 5);
	Recorder.Sample(2.0, 2.0 - Frame, ECell::Idle, ECell::Idle, true);
	TestEqual(TEXT("結果保留到下一個序列"), Recorder.NumFrames(), 5);
	Recorder.Sample(3.0, 3.0 - Frame, ECell::Idle, ECell::Startup, false);
	TestEqual(TEXT("下一個序列開始時清掉上一段"), Recorder.NumFrames(), 2);
	TestEqual(TEXT("新序列起點"), Recorder.GetSequenceStartTime(), 3.0 - Frame);
	Recorder.Sample(3.0 + 1000 * Frame, 3.0 + 1000 * Frame - Frame, ECell::Idle, ECell::Hitstun, false);
	TestEqual(TEXT("超長序列在上限停住"), Recorder.NumFrames(), MaxFrames);
	Recorder.Reset();
	// 30 FPS：一次 Tick 跨兩幀，起點仍是上一個 Tick，所以第一次取樣就有 3 格（起手當幀＋經過的 2 幀）。
	Recorder.Sample(5.0, 5.0 - 2 * Frame, ECell::Startup, ECell::Idle, false);
	TestEqual(TEXT("長幀開始時以上一個 Tick 為起點"), Recorder.NumFrames(), 3);
	Recorder.Reset();
	// 固定 60Hz：World 時間以 float 的 1/60 累加，實測每幀可比真值少約 1e-8 秒；18 幀的攻擊仍須剛好 18 格。
	const double FloatFrame = 1.0 / 60.0 - 1.0e-8;
	double Now = 10.0;
	for (int32 Tick = 0; Tick < 17; ++Tick)
	{
		const double Previous = Now;
		Now += FloatFrame;
		Recorder.Sample(Now, Previous, ECell::Startup, ECell::Idle, false);
	}
	TestEqual(TEXT("float 步進累加誤差不少格"), Recorder.NumFrames(), 18);
	Recorder.Reset();
	TestTrue(TEXT("Reset 清空"), Recorder.NumFrames() == 0 && !Recorder.IsRecording() && Recorder.GetSequenceStartTime() < 0.0);
	return true;
}

#endif
