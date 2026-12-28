// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingCharacter.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingHitRuleTest,
	"TndaFighter.Fighting.Combat.HitRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 不依賴 World 的命中規則：Active、唯一對手（含自傷排除）、Hurtbox 清單過濾、命中集合，依規格順序回報第一個不成立的原因。 */
bool FFightingHitRuleTest::RunTest(const FString& Parameters)
{
	using EHitRule = AFightingCharacter::EHitRule;
	const TArray<FName> HeadAndPelvis = { FName(TEXT("head")), FName(TEXT("pelvis")) };
	TestEqual(TEXT("全部成立時命中"), AFightingCharacter::EvaluateHitRule(true, true, false, HeadAndPelvis, TEXT("head"), false), EHitRule::Hit);
	TestEqual(TEXT("清單內第二個部位也命中"), AFightingCharacter::EvaluateHitRule(true, true, false, HeadAndPelvis, TEXT("pelvis"), false), EHitRule::Hit);
	TestEqual(TEXT("非 Active 一律忽略"), AFightingCharacter::EvaluateHitRule(false, true, false, HeadAndPelvis, TEXT("head"), false), EHitRule::Inactive);
	TestEqual(TEXT("自己或其他 Actor 不是對手"), AFightingCharacter::EvaluateHitRule(true, false, false, HeadAndPelvis, TEXT("head"), false), EHitRule::NotOpponent);
	TestEqual(TEXT("清單外部位完全忽略"), AFightingCharacter::EvaluateHitRule(true, true, false, HeadAndPelvis, TEXT("calf_l"), false), EHitRule::HurtboxNotAllowed);
	// 擊倒／勝利的角色不再接受命中候選；排在部位與去重之前，因此不消耗本招的單次命中。
	TestEqual(TEXT("終態對手的命中候選一律不成立"), AFightingCharacter::EvaluateHitRule(true, true, true, HeadAndPelvis, TEXT("head"), false), EHitRule::TargetEnded);
	TestEqual(TEXT("終態優先於清單外部位"), AFightingCharacter::EvaluateHitRule(true, true, true, HeadAndPelvis, TEXT("calf_l"), false), EHitRule::TargetEnded);
	TestEqual(TEXT("不是 Hurtbox 的元件視為清單外"), AFightingCharacter::EvaluateHitRule(true, true, false, HeadAndPelvis, NAME_None, false), EHitRule::HurtboxNotAllowed);
	TestEqual(TEXT("同一攻擊期間已命中過不再扣血"), AFightingCharacter::EvaluateHitRule(true, true, false, HeadAndPelvis, TEXT("head"), true), EHitRule::AlreadyHit);
	// 清單外接觸不消耗命中：即使先碰到 calf_l，稍後碰到 head 仍應命中（bAlreadyHit 仍為 false 由呼叫端保證）。
	TestEqual(TEXT("清單外接觸後清單內仍可命中"), AFightingCharacter::EvaluateHitRule(true, true, false, HeadAndPelvis, TEXT("head"), false), EHitRule::Hit);
	// 順序：對手檢查先於清單，清單先於命中集合。
	TestEqual(TEXT("非對手優先於清單外"), AFightingCharacter::EvaluateHitRule(true, false, false, HeadAndPelvis, TEXT("calf_l"), true), EHitRule::NotOpponent);
	TestEqual(TEXT("清單外優先於已命中"), AFightingCharacter::EvaluateHitRule(true, true, false, HeadAndPelvis, TEXT("calf_l"), true), EHitRule::HurtboxNotAllowed);

	// 命中結果：防禦優先；非防禦看命中後 HP 與 Damage 表的 Hitstun 幀，不再以實際扣血量把關反應。
	using EHitOutcome = AFightingCharacter::EHitOutcome;
	TestEqual(TEXT("防禦優先於任何硬直與 HP 資料"), AFightingCharacter::EvaluateHitOutcome(true, 0, 0), EHitOutcome::Guard);
	TestEqual(TEXT("HP 大於 0 且 Hitstun 大於 0 進入 Hitstun"), AFightingCharacter::EvaluateHitOutcome(false, 12, 90), EHitOutcome::Hitstun);
	TestEqual(TEXT("Hitstun 為 0 只扣血不硬直"), AFightingCharacter::EvaluateHitOutcome(false, 0, 90), EHitOutcome::DamageOnly);
	TestEqual(TEXT("Damage 為 0 但 Hitstun 大於 0 仍進入 Hitstun"), AFightingCharacter::EvaluateHitOutcome(false, 12, 100), EHitOutcome::Hitstun);
	TestEqual(TEXT("HP 歸零那一擊不進 Hitstun 而是 KnockedOut"), AFightingCharacter::EvaluateHitOutcome(false, 12, 0), EHitOutcome::KnockedOut);
	TestEqual(TEXT("HP 歸零且 Hitstun 為 0 仍是 KnockedOut"), AFightingCharacter::EvaluateHitOutcome(false, 0, 0), EHitOutcome::KnockedOut);

	// 設計幀固定每秒 60 換算；負值視為 0。
	TestTrue(TEXT("12 設計幀為 0.2 秒"), FMath::IsNearlyEqual(AFightingCharacter::ConvertDesignFramesToSeconds(12), 0.2f, 1.e-6f));
	TestTrue(TEXT("0 幀為 0 秒"), FMath::IsNearlyEqual(AFightingCharacter::ConvertDesignFramesToSeconds(0), 0.0f));
	TestTrue(TEXT("負幀夾為 0 秒"), FMath::IsNearlyEqual(AFightingCharacter::ConvertDesignFramesToSeconds(-5), 0.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingCombatStateRuleTest,
	"TndaFighter.Fighting.Combat.CombatStateRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 不依賴 World 的戰鬥狀態純規則：終態不可離開、可行動狀態與硬直狀態的分類；實際轉移由 PIE 案例驗證。 */
bool FFightingCombatStateRuleTest::RunTest(const FString& Parameters)
{
	using EState = ECombatState;
	TestTrue(TEXT("Neutral 可進入 Attacking"), AFightingCharacter::CanTransitionCombatState(EState::Neutral, EState::Attacking));
	TestTrue(TEXT("Attacking 可被命中進入 Hitstun"), AFightingCharacter::CanTransitionCombatState(EState::Attacking, EState::Hitstun));
	TestTrue(TEXT("Blockstun 中未防住的命中可改進 Hitstun"), AFightingCharacter::CanTransitionCombatState(EState::Blockstun, EState::Hitstun));
	TestTrue(TEXT("硬直中歸零可進入 KnockedOut"), AFightingCharacter::CanTransitionCombatState(EState::Hitstun, EState::KnockedOut));
	TestTrue(TEXT("相同狀態視為合法的無操作"), AFightingCharacter::CanTransitionCombatState(EState::KnockedOut, EState::KnockedOut));
	TestFalse(TEXT("KnockedOut 不能回 Neutral"), AFightingCharacter::CanTransitionCombatState(EState::KnockedOut, EState::Neutral));
	TestFalse(TEXT("KnockedOut 不能被再次命中進入 Hitstun"), AFightingCharacter::CanTransitionCombatState(EState::KnockedOut, EState::Hitstun));
	TestFalse(TEXT("Victory 不能回 Attacking"), AFightingCharacter::CanTransitionCombatState(EState::Victory, EState::Attacking));
	TestFalse(TEXT("Victory 不能轉成 KnockedOut"), AFightingCharacter::CanTransitionCombatState(EState::Victory, EState::KnockedOut));

	TestTrue(TEXT("Neutral 可行動"), AFightingCharacter::IsCombatStateActionable(EState::Neutral));
	TestTrue(TEXT("Defending 與 Neutral 權限相同"), AFightingCharacter::IsCombatStateActionable(EState::Defending));
	for (const EState Locked : { EState::Attacking, EState::Hitstun, EState::Blockstun, EState::KnockedOut, EState::Victory })
	{
		TestFalse(*FString::Printf(TEXT("%s 不可行動"), *UEnum::GetValueAsString(Locked)), AFightingCharacter::IsCombatStateActionable(Locked));
	}
	TestTrue(TEXT("Hitstun 是硬直"), AFightingCharacter::IsCombatStateStunned(EState::Hitstun));
	TestTrue(TEXT("Blockstun 是硬直"), AFightingCharacter::IsCombatStateStunned(EState::Blockstun));
	TestFalse(TEXT("Defending 不是硬直"), AFightingCharacter::IsCombatStateStunned(EState::Defending));
	TestFalse(TEXT("KnockedOut 不是硬直"), AFightingCharacter::IsCombatStateStunned(EState::KnockedOut));
	TestTrue(TEXT("KnockedOut 是終態"), AFightingCharacter::IsCombatStateEnded(EState::KnockedOut));
	TestTrue(TEXT("Victory 是終態"), AFightingCharacter::IsCombatStateEnded(EState::Victory));
	TestFalse(TEXT("Hitstun 不是終態"), AFightingCharacter::IsCombatStateEnded(EState::Hitstun));

	// 勝利判定：對手擊倒且自己未在攻擊中、未進終態才立即 Victory；攻擊中等本招收尾，同幀雙倒沒有勝方。
	TestEqual(TEXT("待機時對手擊倒立即 Victory"), AFightingCharacter::ResolveVictoryState(EState::Neutral, true), EState::Victory);
	TestEqual(TEXT("Defending 時對手擊倒立即 Victory"), AFightingCharacter::ResolveVictoryState(EState::Defending, true), EState::Victory);
	TestEqual(TEXT("硬直中對手擊倒立即 Victory"), AFightingCharacter::ResolveVictoryState(EState::Hitstun, true), EState::Victory);
	TestEqual(TEXT("攻擊中等本招收尾再 Victory"), AFightingCharacter::ResolveVictoryState(EState::Attacking, true), EState::Attacking);
	TestEqual(TEXT("同幀雙倒沒有 Victory"), AFightingCharacter::ResolveVictoryState(EState::KnockedOut, true), EState::KnockedOut);
	TestEqual(TEXT("已勝利維持 Victory"), AFightingCharacter::ResolveVictoryState(EState::Victory, true), EState::Victory);
	TestEqual(TEXT("對手未擊倒不改變狀態"), AFightingCharacter::ResolveVictoryState(EState::Neutral, false), EState::Neutral);

	// 待機狀態依防禦意圖在 Neutral／Defending 之間切換；其他狀態不受意圖影響。
	using ESource = EFightingDefenseSource;
	TestEqual(TEXT("Neutral 且意圖非空即為 Defending"), AFightingCharacter::ResolveIdleState(EState::Neutral, ESource::PlayerBackward), EState::Defending);
	TestEqual(TEXT("Defending 意圖消失回 Neutral"), AFightingCharacter::ResolveIdleState(EState::Defending, ESource::None), EState::Neutral);
	TestEqual(TEXT("Defending 意圖持續維持 Defending"), AFightingCharacter::ResolveIdleState(EState::Defending, ESource::CpuForced), EState::Defending);
	TestEqual(TEXT("Neutral 無意圖維持 Neutral"), AFightingCharacter::ResolveIdleState(EState::Neutral, ESource::None), EState::Neutral);
	for (const EState Other : { EState::Attacking, EState::Hitstun, EState::Blockstun, EState::KnockedOut, EState::Victory })
	{
		TestEqual(*FString::Printf(TEXT("%s 不因意圖改變"), *UEnum::GetValueAsString(Other)), AFightingCharacter::ResolveIdleState(Other, ESource::CpuAI), Other);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingBackwardGuardRuleTest,
	"TndaFighter.Fighting.Combat.BackwardGuardRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 後退防禦（玩家防禦意圖）的純資格矩陣，資格改讀戰鬥狀態；即時 Enhanced Input 與位置換算由 PIE 案例驗證。 */
bool FFightingBackwardGuardRuleTest::RunTest(const FString& Parameters)
{
	using EState = ECombatState;
	const auto CanGuard = [](bool bHasControl, bool bGrounded, EState State, ERelativeDirection Direction)
	{
		return AFightingPlayerCharacter::EvaluateBackwardGuardEligibility(bHasControl, bGrounded, State, Direction);
	};

	TestTrue(TEXT("Neutral 落地且即時方向為 4 時意圖成立"),
		CanGuard(true, true, EState::Neutral, ERelativeDirection::Backward4));
	TestTrue(TEXT("Defending 中持續方向 4 意圖持續"),
		CanGuard(true, true, EState::Defending, ERelativeDirection::Backward4));
	TestTrue(TEXT("Blockstun 中持續方向 4 可防下一擊"),
		CanGuard(true, true, EState::Blockstun, ERelativeDirection::Backward4));
	TestFalse(TEXT("失去控制權不可防禦"),
		CanGuard(false, true, EState::Neutral, ERelativeDirection::Backward4));
	TestFalse(TEXT("離地不可防禦"),
		CanGuard(true, false, EState::Neutral, ERelativeDirection::Backward4));
	TestFalse(TEXT("Attacking 不可防禦"),
		CanGuard(true, true, EState::Attacking, ERelativeDirection::Backward4));
	TestFalse(TEXT("Hitstun 不可防禦"),
		CanGuard(true, true, EState::Hitstun, ERelativeDirection::Backward4));
	TestFalse(TEXT("KnockedOut 不可防禦"),
		CanGuard(true, true, EState::KnockedOut, ERelativeDirection::Backward4));
	TestFalse(TEXT("Victory 不可防禦"),
		CanGuard(true, true, EState::Victory, ERelativeDirection::Backward4));
	TestFalse(TEXT("中立方向不可防禦"),
		CanGuard(true, true, EState::Neutral, ERelativeDirection::Neutral));
	TestFalse(TEXT("朝向對手不可防禦"),
		CanGuard(true, true, EState::Neutral, ERelativeDirection::Forward6));
	TestTrue(TEXT("Debug 資格沿用相同規則且合格時無阻擋原因"),
		AFightingPlayerCharacter::GetBackwardGuardBlockReason(
			true, true, EState::Blockstun, ERelativeDirection::Backward4).IsNone());
	TestEqual(TEXT("Debug 先回報失去控制權"),
		AFightingPlayerCharacter::GetBackwardGuardBlockReason(
			false, false, EState::Hitstun, ERelativeDirection::Neutral), FName(TEXT("NoControl")));
	TestEqual(TEXT("Debug 回報 Hitstun"),
		AFightingPlayerCharacter::GetBackwardGuardBlockReason(
			true, true, EState::Hitstun, ERelativeDirection::Backward4), FName(TEXT("Hitstun")));
	TestEqual(TEXT("Debug 回報 Attacking"),
		AFightingPlayerCharacter::GetBackwardGuardBlockReason(
			true, true, EState::Attacking, ERelativeDirection::Backward4), FName(TEXT("Attacking")));
	TestEqual(TEXT("Debug 回報終態"),
		AFightingPlayerCharacter::GetBackwardGuardBlockReason(
			true, true, EState::KnockedOut, ERelativeDirection::Backward4), FName(TEXT("KnockedOut")));
	TestEqual(TEXT("Debug 回報即時方向不成立"),
		AFightingPlayerCharacter::GetBackwardGuardBlockReason(
			true, true, EState::Neutral, ERelativeDirection::Neutral), FName(TEXT("Direction")));
	return true;
}

#endif
