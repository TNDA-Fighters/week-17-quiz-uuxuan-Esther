// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Fighting/FightingCommandLink.h"
#include "Fighting/FightingCommandLinkNotify.h"
#include "Fighting/FightingAirborneArcNotifyState.h"
#include "Fighting/FightingFrameBar.h"
#include "Fighting/FightingDamageNotifyState.h"
#include "Animation/AnimMontage.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingNotifyTimingTest, "TndaFighter.Fighting.CommandLink.NotifyTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 正式資產回讀與 transient 錯誤 fixture 共用解析器；不修改已保存的 Montage。 */
bool FFightingNotifyTimingTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Name : {TEXT("AM_Attack_01"), TEXT("AM_Attack_02"), TEXT("AM_Attack_03")})
	{
		UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, *FString::Printf(TEXT("/Game/Fighting/Anims/%s.%s"), Name, Name));
		FFightingAttackTiming Timing;
		TArray<FString> Errors;
		TestTrue(*FString::Printf(TEXT("%s 正式時間資料合法"), Name), FFightingAttackTiming::ReadMontage(Montage, Timing, Errors));
		// Week 08 以 Damage 前 4／後 5／再 10 幀配置，但執行期只讀實際秒數；使用者提交 5ec37df 把 Notify 分到不同 track
		// 後各資產秒數已各自調整，這裡只守正式資產必須提供的規則：預約早於 Damage、Enable 晚於 Damage 結束、接招窗口至少 5 幀。
		const float PreorderFrames = (Timing.DamageBegin - Timing.Preorder) * 60.0f;
		const float EnableFrames = (Timing.Enable - Timing.DamageEnd) * 60.0f;
		const float LinkFrames = (Timing.Disable - Timing.Enable) * 60.0f;
		AddInfo(FString::Printf(TEXT("%s: Preorder 早於 Damage %.2f 幀、Enable 晚於 Damage 結束 %.2f 幀、接招窗口 %.2f 幀"),
			Name, PreorderFrames, EnableFrames, LinkFrames));
		// 秒數換算回設計幀會有 float 誤差（5 幀可能算成 4.99999），比較時容許 0.001 幀。
		constexpr float FrameTolerance = 1.0e-3f;
		TestTrue(TEXT("Preorder 至少早於 Damage 1 設計幀"), PreorderFrames >= 1.0f - FrameTolerance);
		TestTrue(TEXT("Enable 至少晚於 Damage 結束 1 設計幀"), EnableFrames >= 1.0f - FrameTolerance);
		TestTrue(TEXT("接招窗口至少 5 設計幀"), LinkFrames >= 5.0f - FrameTolerance);
	}
	UAnimMontage* Original = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Attack_01.AM_Attack_01"));
	if (!TestNotNull(TEXT("原始 Montage"), Original)) { return false; }
	const auto CheckInvalid = [&](const TCHAR* Label, TFunctionRef<void(UAnimMontage*)> Change)
	{
		TStrongObjectPtr<UAnimMontage> Copy(DuplicateObject<UAnimMontage>(Original, GetTransientPackage()));
		Change(Copy.Get());
		FFightingAttackTiming Timing;
		TArray<FString> Errors;
		TestFalse(Label, FFightingAttackTiming::ReadMontage(Copy.Get(), Timing, Errors));
		TestTrue(TEXT("失敗有可定位原因"), !Errors.IsEmpty());
		TestFalse(TEXT("失敗輸出不能開窗"), Timing.IsValid());
	};
	for (int32 Index = 0; Index < Original->Notifies.Num(); ++Index)
	{
		CheckInvalid(TEXT("任一通知缺漏皆拒絕"), [Index](UAnimMontage* M) { M->Notifies.RemoveAt(Index); });
		CheckInvalid(TEXT("任一通知重複皆拒絕"), [Index](UAnimMontage* M) { const FAnimNotifyEvent Event = M->Notifies[Index]; M->Notifies.Add(Event); });
	}
	for (const float Time : {-1.0f, 0.9f, std::numeric_limits<float>::infinity()})
	{
		CheckInvalid(TEXT("Preorder 越界／錯序／非有限皆拒絕"), [Time](UAnimMontage* M)
		{
			for (FAnimNotifyEvent& Event : M->Notifies)
			{
				if (Event.Notify && Event.Notify->IsA<UFightingCommandLinkPreorderNotify>()) { Event.SetTime(Time); }
			}
		});
	}
	// 作者調整標記後應直接讀取新的素材秒數，不能把 4／5／10 幀配置當作執行期硬限制。
	// 新 Enable 取 Damage 結束與 Disable 的中點，不依賴正式素材的長度（Week 11 起 X 只有 18 幀）。
	FFightingAttackTiming OriginalTiming;
	TArray<FString> Errors;
	TestTrue(TEXT("原始 Montage 時間資料合法"), FFightingAttackTiming::ReadMontage(Original, OriginalTiming, Errors));
	const float EditedEnable = (OriginalTiming.DamageEnd + OriginalTiming.Disable) * 0.5f;
	TStrongObjectPtr<UAnimMontage> Edited(DuplicateObject<UAnimMontage>(Original, GetTransientPackage()));
	for (FAnimNotifyEvent& Event : Edited->Notifies)
	{
		if (Event.Notify && Event.Notify->IsA<UFightingCommandLinkEnableNotify>()) { Event.SetTime(EditedEnable); }
	}
	FFightingAttackTiming EditedTiming;
	TestTrue(TEXT("合法自訂標記時間可用"), FFightingAttackTiming::ReadMontage(Edited.Get(), EditedTiming, Errors));
	TestEqual(TEXT("讀實際 Enable 而非相對幀數"), EditedTiming.Enable, EditedEnable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingNoDamageLinkTimingTest, "TndaFighter.Fighting.CommandLink.NoDamageLinkTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 帶三種 Link 標記的無傷害招式（越頂接 6X，ADR-0009）：落地前 Startup、落地起 Link、Disable 起 Recovery；
 * Preorder 起可預約、Enable 起可接。標記只出現一部分、Preorder 早於起跳、Enable 早於落地都拒絕。
 */
bool FFightingNoDamageLinkTimingTest::RunTest(const FString& Parameters)
{
	UAnimMontage* Original = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Attack_01.AM_Attack_01"));
	if (!TestNotNull(TEXT("原始 Montage"), Original)) { return false; }
	constexpr float Takeoff = 8.0f / 60.0f;
	constexpr float Landing = 20.0f / 60.0f;
	constexpr float Disable = 26.0f / 60.0f;
	// 素材長 30 幀；離地 8～20，Preorder 8、Enable 20、Disable 26，與正式 AM_CrossOver 的配置比例相同。
	const auto MakeFixture = [&](float Preorder, float Enable, bool bWithPreorder = true, bool bWithEnable = true, bool bWithDisable = true)
	{
		TStrongObjectPtr<UAnimMontage> Copy(DuplicateObject<UAnimMontage>(Original, GetTransientPackage()));
		Copy->Notifies.Reset();
		FAnimNotifyEvent& Arc = Copy->Notifies.AddDefaulted_GetRef();
		Arc.NotifyStateClass = NewObject<UFightingAirborneArcNotifyState>(Copy.Get());
		Arc.SetTime(Takeoff);
		Arc.SetDuration(Landing - Takeoff);
		const auto Add = [&Copy](UAnimNotify* Notify, float Time)
		{
			FAnimNotifyEvent& Event = Copy->Notifies.AddDefaulted_GetRef();
			Event.Notify = Notify;
			Event.SetTime(Time);
		};
		if (bWithPreorder) { Add(NewObject<UFightingCommandLinkPreorderNotify>(Copy.Get()), Preorder); }
		if (bWithEnable) { Add(NewObject<UFightingCommandLinkEnableNotify>(Copy.Get()), Enable); }
		if (bWithDisable) { Add(NewObject<UFightingCommandLinkDisableNotify>(Copy.Get()), Disable); }
		return Copy;
	};
	TStrongObjectPtr<UAnimMontage> Fixture = MakeFixture(Takeoff, Landing);
	FFightingAttackTiming Timing;
	TArray<FString> Errors;
	TestTrue(TEXT("離地段加三種 Link 標記可讀取"), FFightingAttackTiming::ReadMontage(Fixture.Get(), Timing, Errors));
	TestTrue(TEXT("讀取成功不列錯"), Errors.IsEmpty());
	TestTrue(TEXT("仍是無傷害招式"), Timing.IsNoDamage());
	TestTrue(TEXT("另有離地段"), Timing.HasAirborne());
	TestTrue(TEXT("帶 Link 標記"), Timing.HasLinkMarkers());
	TestTrue(TEXT("時間資料有效"), Timing.IsValid());
	TestEqual(TEXT("Preorder 秒數"), Timing.Preorder, Takeoff);
	TestEqual(TEXT("Enable 秒數"), Timing.Enable, Landing);
	TestEqual(TEXT("Disable 秒數"), Timing.Disable, Disable);
	// 階段：落地前 Startup（空中被打仍是破招）、落地起 Link、Disable 起 Recovery（兩者被打都是確反）。
	TestTrue(TEXT("出招當下為 Startup"), Timing.PhaseAt(0.0f) == EFightingAttackPhase::Startup);
	TestTrue(TEXT("離地中仍為 Startup"), Timing.PhaseAt(14.0f / 60.0f) == EFightingAttackPhase::Startup);
	TestTrue(TEXT("落地當幀進入 Link"), Timing.PhaseAt(Landing) == EFightingAttackPhase::Link);
	TestTrue(TEXT("Disable 前仍為 Link"), Timing.PhaseAt(25.0f / 60.0f) == EFightingAttackPhase::Link);
	TestTrue(TEXT("Disable 起 Recovery"), Timing.PhaseAt(Disable) == EFightingAttackPhase::Recovery);
	TestTrue(TEXT("收招前仍為 Recovery"), Timing.PhaseAt(Timing.Length - 0.01f) == EFightingAttackPhase::Recovery);
	TestFalse(TEXT("起跳前不可預約"), Timing.CanPreorder(7.0f / 60.0f));
	TestTrue(TEXT("起跳幀起可預約（是否越過由角色另判）"), Timing.CanPreorder(Takeoff));
	TestTrue(TEXT("空中可預約"), Timing.CanPreorder(14.0f / 60.0f));
	TestFalse(TEXT("空中不可接"), Timing.CanLink(14.0f / 60.0f));
	TestTrue(TEXT("落地幀起可接"), Timing.CanLink(Landing));
	TestTrue(TEXT("Disable 前仍可接"), Timing.CanLink(25.0f / 60.0f));
	TestFalse(TEXT("Disable 起關窗"), Timing.CanLink(Disable));
	TestFalse(TEXT("Disable 起不收預約"), Timing.CanPreorder(Disable));
	TestTrue(TEXT("空中被打為破招"), AFightingCharacter::ClassifyHit(true, Timing.PhaseAt(14.0f / 60.0f), false) == EFightingHitClassification::CounterHit);
	TestTrue(TEXT("Link 階段被打為確反"), AFightingCharacter::ClassifyHit(true, Timing.PhaseAt(Landing), false) == EFightingHitClassification::Punish);
	TestTrue(TEXT("Frame Bar 落地後為接招窗口"), FightingFrameBar::ClassifyCell(ECombatState::Attacking, Timing.PhaseAt(Landing), true) == EFightingFrameBarCell::LinkWindow);
	// 標記組合與時序限制。
	const auto CheckInvalid = [&](const TCHAR* Label, TStrongObjectPtr<UAnimMontage> Montage, const TCHAR* Field)
	{
		FFightingAttackTiming Invalid;
		TArray<FString> InvalidErrors;
		TestFalse(Label, FFightingAttackTiming::ReadMontage(Montage.Get(), Invalid, InvalidErrors));
		TestTrue(*FString::Printf(TEXT("%s 定位 %s"), Label, Field), InvalidErrors.ContainsByPredicate([Field](const FString& E) { return E.Contains(Field); }));
		TestFalse(TEXT("失敗輸出不能開窗"), Invalid.CanPreorder(Landing));
	};
	CheckInvalid(TEXT("只有 Preorder 拒絕"), MakeFixture(Takeoff, Landing, true, false, false), TEXT("EnableNotify"));
	CheckInvalid(TEXT("缺 Disable 拒絕"), MakeFixture(Takeoff, Landing, true, true, false), TEXT("DisableNotify"));
	CheckInvalid(TEXT("Preorder 早於起跳拒絕"), MakeFixture(6.0f / 60.0f, Landing), TEXT("LinkNotify"));
	CheckInvalid(TEXT("Enable 早於落地拒絕"), MakeFixture(Takeoff, 18.0f / 60.0f), TEXT("LinkNotify"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingNoDamageTimingTest, "TndaFighter.Fighting.CommandLink.NoDamageTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 無傷害招式（越頂）只以一段離地 NotifyState 標示時間：出招到落地為 Startup、之後為 Recovery，沒有 Active 與 Link。 */
bool FFightingNoDamageTimingTest::RunTest(const FString& Parameters)
{
	UAnimMontage* Original = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Attack_01.AM_Attack_01"));
	if (!TestNotNull(TEXT("原始 Montage"), Original)) { return false; }
	// 以正式攻擊素材為底，拆掉全部攻擊 Notify，再放一段離地 NotifyState：第 8 幀起跳、第 20 幀落地（素材長 30 幀以上）。
	const auto MakeFixture = [&](float Begin, float End)
	{
		TStrongObjectPtr<UAnimMontage> Copy(DuplicateObject<UAnimMontage>(Original, GetTransientPackage()));
		Copy->Notifies.Reset();
		FAnimNotifyEvent& Event = Copy->Notifies.AddDefaulted_GetRef();
		Event.NotifyStateClass = NewObject<UFightingAirborneArcNotifyState>(Copy.Get());
		Event.SetTime(Begin);
		Event.SetDuration(End - Begin);
		return Copy;
	};
	constexpr float Takeoff = 8.0f / 60.0f;
	constexpr float Landing = 20.0f / 60.0f;
	TStrongObjectPtr<UAnimMontage> Fixture = MakeFixture(Takeoff, Landing);
	FFightingAttackTiming Timing;
	TArray<FString> Errors;
	TestTrue(TEXT("只有離地 NotifyState 的 Montage 可讀取"), FFightingAttackTiming::ReadMontage(Fixture.Get(), Timing, Errors));
	TestTrue(TEXT("讀取成功不列錯"), Errors.IsEmpty());
	TestTrue(TEXT("標記為無傷害招式"), Timing.IsNoDamage());
	// 「打不打人」與「有沒有離地段」是兩件獨立的事實，分別讀取。
	TestTrue(TEXT("另有離地段"), Timing.HasAirborne());
	TestEqual(TEXT("未改參數時沿用標記預設水平距離"), Timing.AirborneDistanceCm, 200.0f);
	TestEqual(TEXT("未改參數時沿用標記預設頂點高度"), Timing.AirborneApexHeightCm, 110.0f);
	TestTrue(TEXT("時間資料有效"), Timing.IsValid());
	TestEqual(TEXT("起跳秒數"), Timing.AirborneBegin, Takeoff);
	TestEqual(TEXT("落地秒數"), Timing.AirborneEnd, Landing);
	TestTrue(TEXT("出招當下為 Startup"), Timing.PhaseAt(0.0f) == EFightingAttackPhase::Startup);
	TestTrue(TEXT("離地中仍為 Startup"), Timing.PhaseAt(14.0f / 60.0f) == EFightingAttackPhase::Startup);
	TestTrue(TEXT("落地當幀進入 Recovery"), Timing.PhaseAt(Landing) == EFightingAttackPhase::Recovery);
	TestTrue(TEXT("收招前仍為 Recovery"), Timing.PhaseAt(Timing.Length - 0.01f) == EFightingAttackPhase::Recovery);
	TestFalse(TEXT("沒有 Link 標記"), Timing.HasLinkMarkers());
	for (const float Position : {0.0f, Takeoff, 14.0f / 60.0f, Landing, Timing.Length - 0.01f})
	{
		TestFalse(TEXT("沒有 Link 標記的無傷害招式不開放預約"), Timing.CanPreorder(Position));
		TestFalse(TEXT("沒有 Link 標記的無傷害招式不開放接招"), Timing.CanLink(Position));
	}
	// 階段直接決定命中分類與 Frame Bar：空中被打屬破招、落地後被打屬確反；Frame Bar 只有發生格與後搖兩段。
	const EFightingAttackPhase AirPhase = Timing.PhaseAt(14.0f / 60.0f);
	const EFightingAttackPhase LandedPhase = Timing.PhaseAt(Landing);
	TestTrue(TEXT("空中被打為破招"), AFightingCharacter::ClassifyHit(true, AirPhase, false) == EFightingHitClassification::CounterHit);
	TestTrue(TEXT("落地後被打為確反"), AFightingCharacter::ClassifyHit(true, LandedPhase, false) == EFightingHitClassification::Punish);
	TestTrue(TEXT("Frame Bar 空中為發生格"), FightingFrameBar::ClassifyCell(ECombatState::Attacking, AirPhase, false) == EFightingFrameBarCell::Startup);
	TestTrue(TEXT("Frame Bar 落地後為後搖"), FightingFrameBar::ClassifyCell(ECombatState::Attacking, LandedPhase, false) == EFightingFrameBarCell::Recovery);
	// 有傷害招式讀到的時間資料不得被誤判為無傷害。
	FFightingAttackTiming DamageTiming;
	TestTrue(TEXT("正式攻擊可讀取"), FFightingAttackTiming::ReadMontage(Original, DamageTiming, Errors));
	TestFalse(TEXT("正式攻擊不是無傷害招式"), DamageTiming.IsNoDamage());
	TestFalse(TEXT("正式攻擊沒有離地段"), DamageTiming.HasAirborne());
	// 軌跡參數由標記實例提供並快照進時間資料，不同招式可各自調整。
	{
		TStrongObjectPtr<UAnimMontage> Custom = MakeFixture(Takeoff, Landing);
		UFightingAirborneArcNotifyState* Arc = Cast<UFightingAirborneArcNotifyState>(Custom->Notifies[0].NotifyStateClass);
		if (!TestNotNull(TEXT("fixture 標記可轉型"), Arc)) { return false; }
		Arc->HorizontalDistanceCm = 150.0f;
		Arc->ApexHeightCm = 40.0f;
		FFightingAttackTiming CustomTiming;
		TArray<FString> CustomErrors;
		TestTrue(TEXT("自訂參數的標記可讀取"), FFightingAttackTiming::ReadMontage(Custom.Get(), CustomTiming, CustomErrors));
		TestEqual(TEXT("讀到自訂水平距離"), CustomTiming.AirborneDistanceCm, 150.0f);
		TestEqual(TEXT("讀到自訂頂點高度"), CustomTiming.AirborneApexHeightCm, 40.0f);
	}
	// 軌跡形狀：曲線留空時沿用拋物線高度與等速水平，AirborneArcAt 回傳（水平公分, 高度公分）。
	TestTrue(TEXT("預設起跳點"), Timing.AirborneArcAt(0.0f).Equals(FVector2D(0.0, 0.0), 1.0e-3));
	TestTrue(TEXT("預設中點為一半距離與頂點高度"), Timing.AirborneArcAt(0.5f).Equals(FVector2D(100.0, 110.0), 1.0e-3));
	TestTrue(TEXT("預設落地點"), Timing.AirborneArcAt(1.0f).Equals(FVector2D(200.0, 0.0), 1.0e-3));
	TestTrue(TEXT("預設拋物線四分之一處"), Timing.AirborneArcAt(0.25f).Equals(FVector2D(50.0, 82.5), 1.0e-3));
	// 自訂曲線：時間 0～1 對應高度比例與水平進度比例，起招時快照；之後改標記不影響已讀出的時間資料。
	{
		TStrongObjectPtr<UAnimMontage> Shaped = MakeFixture(Takeoff, Landing);
		UFightingAirborneArcNotifyState* Arc = Cast<UFightingAirborneArcNotifyState>(Shaped->Notifies[0].NotifyStateClass);
		if (!TestNotNull(TEXT("曲線 fixture 標記可轉型"), Arc)) { return false; }
		FRichCurve& Height = *Arc->HeightCurve.GetRichCurve();
		Height.AddKey(0.0f, 0.0f);
		Height.AddKey(0.4f, 1.0f);
		Height.AddKey(1.0f, 0.0f);
		FRichCurve& Progress = *Arc->ProgressCurve.GetRichCurve();
		Progress.AddKey(0.0f, 0.0f);
		Progress.AddKey(0.5f, 0.7f);
		Progress.AddKey(1.0f, 1.0f);
		FFightingAttackTiming ShapedTiming;
		TArray<FString> ShapedErrors;
		TestTrue(TEXT("合法曲線可讀取"), FFightingAttackTiming::ReadMontage(Shaped.Get(), ShapedTiming, ShapedErrors));
		Height.Reset();
		Progress.Reset();
		TestEqual(TEXT("頂點提早到 0.4 且達到頂點高度"), ShapedTiming.AirborneArcAt(0.4f).Y, 110.0);
		TestEqual(TEXT("水平進度依曲線，0.5 時已走 70%"), ShapedTiming.AirborneArcAt(0.5f).X, 140.0);
		TestTrue(TEXT("曲線落地點仍是完整距離、回到起跳高度"), ShapedTiming.AirborneArcAt(1.0f).Equals(FVector2D(200.0, 0.0), 1.0e-3));
	}

	const auto CheckInvalid = [&](const TCHAR* Label, TFunctionRef<void(UAnimMontage*)> Change)
	{
		TStrongObjectPtr<UAnimMontage> Copy = MakeFixture(Takeoff, Landing);
		Change(Copy.Get());
		FFightingAttackTiming Invalid;
		TArray<FString> InvalidErrors;
		TestFalse(Label, FFightingAttackTiming::ReadMontage(Copy.Get(), Invalid, InvalidErrors));
		TestTrue(TEXT("失敗有可定位原因"), !InvalidErrors.IsEmpty());
		TestFalse(TEXT("失敗輸出無效"), Invalid.IsValid());
	};
	CheckInvalid(TEXT("兩段離地 NotifyState 拒絕"), [](UAnimMontage* M) { const FAnimNotifyEvent Event = M->Notifies[0]; M->Notifies.Add(Event); });
	CheckInvalid(TEXT("離地與 Damage 並存拒絕"), [&](UAnimMontage* M)
	{
		for (const FAnimNotifyEvent& Event : Original->Notifies)
		{
			if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UFightingDamageNotifyState>()) { M->Notifies.Add(Event); }
		}
	});
	CheckInvalid(TEXT("離地與 Link Notify 並存拒絕"), [&](UAnimMontage* M)
	{
		for (const FAnimNotifyEvent& Event : Original->Notifies)
		{
			if (Event.Notify && Event.Notify->IsA<UFightingCommandLinkPreorderNotify>()) { M->Notifies.Add(Event); }
		}
	});
	CheckInvalid(TEXT("落地晚於素材長度拒絕"), [](UAnimMontage* M) { M->Notifies[0].SetDuration(M->GetPlayLength()); });
	CheckInvalid(TEXT("零長度離地拒絕"), [](UAnimMontage* M) { M->Notifies[0].SetDuration(0.0f); });
	CheckInvalid(TEXT("負的水平距離拒絕"), [](UAnimMontage* M) { Cast<UFightingAirborneArcNotifyState>(M->Notifies[0].NotifyStateClass)->HorizontalDistanceCm = -1.0f; });
	CheckInvalid(TEXT("非有限的頂點高度拒絕"), [](UAnimMontage* M) { Cast<UFightingAirborneArcNotifyState>(M->Notifies[0].NotifyStateClass)->ApexHeightCm = std::numeric_limits<float>::quiet_NaN(); });
	// 目前限制：無傷害招式的 Startup／Recovery 以落地分界，所以必須帶離地段；沒有任何標記的 Montage 不是合法的無傷害招式。
	CheckInvalid(TEXT("沒有任何標記拒絕"), [](UAnimMontage* M) { M->Notifies.Reset(); });
	// 目前限制：有傷害招式還不支援離地段；完整的四種攻擊標記再加一段離地段也要拒絕，而不是被當成無傷害招式。
	CheckInvalid(TEXT("完整有傷害招式加離地段拒絕"), [&](UAnimMontage* M)
	{
		const FAnimNotifyEvent Airborne = M->Notifies[0];
		M->Notifies = Original->Notifies;
		M->Notifies.Add(Airborne);
	});
	// 曲線必須從起跳點出發、在完整距離與起跳高度落地；水平進度不得倒退，避免掃掠方向反轉。
	const auto ArcOf = [](UAnimMontage* M) { return Cast<UFightingAirborneArcNotifyState>(M->Notifies[0].NotifyStateClass); };
	CheckInvalid(TEXT("高度曲線落地不回到 0 拒絕"), [&](UAnimMontage* M)
	{
		FRichCurve& Curve = *ArcOf(M)->HeightCurve.GetRichCurve();
		Curve.AddKey(0.0f, 0.0f);
		Curve.AddKey(1.0f, 0.3f);
	});
	CheckInvalid(TEXT("水平進度不是從 0 到 1 拒絕"), [&](UAnimMontage* M)
	{
		FRichCurve& Curve = *ArcOf(M)->ProgressCurve.GetRichCurve();
		Curve.AddKey(0.0f, 0.0f);
		Curve.AddKey(1.0f, 0.8f);
	});
	CheckInvalid(TEXT("水平進度倒退拒絕"), [&](UAnimMontage* M)
	{
		FRichCurve& Curve = *ArcOf(M)->ProgressCurve.GetRichCurve();
		Curve.AddKey(0.0f, 0.0f);
		Curve.AddKey(0.5f, 0.9f);
		Curve.AddKey(0.7f, 0.6f);
		Curve.AddKey(1.0f, 1.0f);
	});
	return true;
}

#endif
