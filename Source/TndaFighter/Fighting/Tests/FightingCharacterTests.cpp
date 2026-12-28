// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/Camera/FightingCameraDirector.h"
#include "Fighting/Camera/FightingCameraShot.h"
#include "Fighting/FightingCharacter.h"
#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Animation/AnimMontage.h"
#include "Misc/AutomationTest.h"

struct FFightingCameraDirectorTestAccess
{
	static void RegisterShot(
		FFightingCameraDirector& Director,
		ECombatCameraShot Shot,
		TUniquePtr<IFightingCameraShot> Adapter)
	{
		Director.RegisterTestShot(Shot, MoveTemp(Adapter));
	}

	static bool IsShotRegistered(const FFightingCameraDirector& Director, ECombatCameraShot Shot)
	{
		return Director.IsShotRegistered(Shot);
	}
};

/**
 * 僅供 Automation 驗證反應結束回呼的 instance 身分保護與硬直解除點。正式硬直仍由 TryApplyHit、
 * QueueStun 與 BeginStun 建立；這裡不建立新公開 API，也不寫入資產。
 */
struct FFightingCharacterTestAccess
{
	/** 暫時移除 CDO 的防禦 Montage，驗證合法 Guard 仍進入 Blockstun 且由計時到期解除，不因播放失敗永久鎖定或回滾。 */
	static bool VerifyUnavailableDefenseDoesNotLock(FAutomationTestBase& Test)
	{
		AFightingPlayerCharacter* Character = GetMutableDefault<AFightingPlayerCharacter>();
		if (!Test.TestNotNull(TEXT("角色 CDO 可供缺失防禦反應測試"), Character))
		{
			return false;
		}
		const TObjectPtr<UAnimMontage> PreviousDefenseMontage = Character->DefenseMontage;
		const ECombatState PreviousState = Character->CombatState;
		Character->DefenseMontage = nullptr;
		Character->CombatState = ECombatState::Neutral;
		Test.AddExpectedError(TEXT("Guard reaction unavailable"), EAutomationExpectedErrorFlags::Contains, 1);
		// CDO 沒有 World 因此不建立計時器；狀態轉移與到期解除仍走正式入口。
		Character->BeginStun(ECombatState::Blockstun, 8);
		const bool bEnteredStunWithoutMontage = Character->GetCombatState() == ECombatState::Blockstun
			&& Character->GetReactionType() == EFightingReactionType::Defense
			&& Character->ReactionInstanceId == INDEX_NONE;
		Character->HandleStunExpired();
		const bool bReleasedByTimer = Character->GetCombatState() == ECombatState::Neutral
			&& !Character->IsInReaction()
			&& Character->GetReactionType() == EFightingReactionType::None;
		Character->DefenseMontage = PreviousDefenseMontage;
		Character->CombatState = PreviousState;
		return Test.TestTrue(TEXT("防禦 Montage 缺失仍進入 Blockstun 且不播放"), bEnteredStunWithoutMontage)
			&& Test.TestTrue(TEXT("硬直到期解除，Montage 缺失不永久鎖定"), bReleasedByTimer);
	}

	static bool VerifyMissingEndMontageKeepsTerminalState(FAutomationTestBase& Test)
	{
		AFightingPlayerCharacter* Character = GetMutableDefault<AFightingPlayerCharacter>();
		if (!Test.TestNotNull(TEXT("角色 CDO 可供缺失結束 Montage 測試"), Character))
		{
			return false;
		}
		const TObjectPtr<UAnimMontage> PreviousEndLost = Character->EndLostMontage;
		const TObjectPtr<UAnimMontage> PreviousEndWin = Character->EndWinMontage;
		const ECombatState PreviousState = Character->CombatState;
		// CDO 沒有 World 與 AnimInstance：結束 Montage 缺失只記 Warning，KnockedOut／Victory 狀態仍成立且沒有播放身分。
		Character->EndLostMontage = nullptr;
		Character->EndWinMontage = nullptr;
		Character->CombatState = ECombatState::Neutral;
		Test.AddExpectedError(TEXT("KnockedOut reaction unavailable"), EAutomationExpectedErrorFlags::Contains, 1);
		Character->BeginKnockedOut(EFightingKnockOutCause::Depleted);
		const bool bKnockedOutWithoutMontage = Character->GetCombatState() == ECombatState::KnockedOut
			&& Character->ReactionInstanceId == INDEX_NONE;
		Character->CombatState = ECombatState::Neutral;
		Character->KnockOutCause = EFightingKnockOutCause::None;
		Test.AddExpectedError(TEXT("Victory reaction unavailable"), EAutomationExpectedErrorFlags::Contains, 1);
		Character->EnterVictory(TEXT("Test"));
		const bool bVictoryWithoutMontage = Character->GetCombatState() == ECombatState::Victory
			&& Character->ReactionInstanceId == INDEX_NONE;
		Character->EndLostMontage = PreviousEndLost;
		Character->EndWinMontage = PreviousEndWin;
		Character->CombatState = PreviousState;
		return Test.TestTrue(TEXT("AM_EndLost 缺失仍進入 KnockedOut"), bKnockedOutWithoutMontage)
			&& Test.TestTrue(TEXT("AM_EndWin 缺失仍進入 Victory"), bVictoryWithoutMontage);
	}

	static bool VerifyReactionEndCallbackLifecycle(FAutomationTestBase& Test)
	{
		AFightingPlayerCharacter* Character = GetMutableDefault<AFightingPlayerCharacter>();
		if (!Test.TestNotNull(TEXT("角色 CDO 可供回呼生命週期測試"), Character))
		{
			return false;
		}
		const ECombatState PreviousState = Character->CombatState;
		const TWeakObjectPtr<UAnimInstance> PreviousOwner = Character->ReactionAnimInstance;
		const int32 PreviousInstanceId = Character->ReactionInstanceId;
		const TWeakObjectPtr<UAnimMontage> PreviousMontage = Character->ActiveReactionMontage;
		const ECombatState PreviousPendingState = Character->PendingStunState;
		const int32 PreviousPendingFrames = Character->PendingStunFrames;

		// 模擬第二次反應已取代第一個播放 instance；舊 Blend Out 回呼不得解除新鎖定。
		// 直接寫入私有狀態只為隔離回呼身分驗證，正式流程一律經 SetCombatState。
		Character->CombatState = ECombatState::Blockstun;
		Character->ReactionAnimInstance.Reset();
		Character->ReactionInstanceId = 202;
		Character->ActiveReactionMontage.Reset();
		Character->HandleReactionEnded(nullptr, false, nullptr, 201);
		const bool bStaleCallbackIgnored = Character->GetCombatState() == ECombatState::Blockstun
			&& Character->GetReactionType() == EFightingReactionType::Defense;
		// 相同 instance 的結束回呼只釋放播放身分；硬直由計時器解除，動畫播完仍停在待機且維持鎖定。
		Character->HandleReactionEnded(nullptr, false, nullptr, 202);
		const bool bCurrentCallbackKeepsStun = Character->GetCombatState() == ECombatState::Blockstun
			&& Character->ReactionInstanceId == INDEX_NONE;
		// 計時器到期才是唯一解除點；Montage 早已結束時不需要再停止任何播放。
		Character->HandleStunExpired();
		const bool bCurrentCallbackReleased = Character->GetCombatState() == ECombatState::Neutral
			&& Character->GetReactionType() == EFightingReactionType::None;

		Character->CombatState = PreviousState;
		Character->ReactionAnimInstance = PreviousOwner;
		Character->ReactionInstanceId = PreviousInstanceId;
		Character->ActiveReactionMontage = PreviousMontage;
		Character->PendingStunState = PreviousPendingState;
		Character->PendingStunFrames = PreviousPendingFrames;
		return Test.TestTrue(TEXT("舊反應結束回呼不解除後來重播的反應鎖定"), bStaleCallbackIgnored)
			&& Test.TestTrue(TEXT("反應 Montage 結束只釋放播放，硬直仍在"), bCurrentCallbackKeepsStun)
			&& Test.TestTrue(TEXT("硬直計時到期才解除鎖定"), bCurrentCallbackReleased);
	}

	/** 同幀結算點排入的擊倒結果；Actor 為 CDO，沒有 World 與 AnimInstance。 */
	struct FMatchOutcome
	{
		ECombatState Player = ECombatState::Neutral;
		ECombatState Cpu = ECombatState::Neutral;
		EFightingKnockOutCause PlayerCause = EFightingKnockOutCause::None;
		EFightingKnockOutCause CpuCause = EFightingKnockOutCause::None;
	};

	/**
	 * 以玩家與 CPU 的 CDO 暫時互為對手，依正式結算點順序「雙方排入 → 雙方套用 → 雙方判勝負」跑一幀，
	 * 驗證出界與 HP 歸零共用延後套用：同幀雙方落敗時沒有勝方。PlayerCauses／CpuCauses 依序排入，空陣列表示本幀沒有落敗。
	 */
	static FMatchOutcome ResolveOneFrame(FAutomationTestBase& Test,
		std::initializer_list<EFightingKnockOutCause> PlayerCauses, std::initializer_list<EFightingKnockOutCause> CpuCauses)
	{
		AFightingCharacter* Player = GetMutableDefault<AFightingPlayerCharacter>();
		AFightingCharacter* Cpu = GetMutableDefault<AFightingCpuCharacter>();
		AFightingCharacter* const Fighters[] = { Player, Cpu };
		struct FSaved { ECombatState State; EFightingKnockOutCause Cause; TWeakObjectPtr<AFightingCharacter> Opponent; };
		const FSaved Saved[] = {
			{ Player->CombatState, Player->KnockOutCause, Player->Opponent },
			{ Cpu->CombatState, Cpu->KnockOutCause, Cpu->Opponent } };
		for (AFightingCharacter* Fighter : Fighters)
		{
			Fighter->CombatState = ECombatState::Neutral;
			Fighter->KnockOutCause = EFightingKnockOutCause::None;
		}
		// 直接寫入私有對手參照只為在沒有 World 的 CDO 上建立配對；正式流程由 GameMode 呼叫 SetOpponent。
		Player->Opponent = Cpu;
		Cpu->Opponent = Player;
		// CDO 沒有 AnimInstance：結束動作只記 Warning，終態仍成立。
		Test.AddExpectedError(TEXT("reaction unavailable"), EAutomationExpectedErrorFlags::Contains, 0);
		for (const EFightingKnockOutCause Cause : PlayerCauses) { Player->QueueKnockedOut(Cause); }
		for (const EFightingKnockOutCause Cause : CpuCauses) { Cpu->QueueKnockedOut(Cause); }
		Player->ApplyPendingStun();
		Cpu->ApplyPendingStun();
		Player->ResolveMatchOutcome();
		Cpu->ResolveMatchOutcome();
		const FMatchOutcome Outcome{ Player->CombatState, Cpu->CombatState, Player->KnockOutCause, Cpu->KnockOutCause };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Fighters); ++Index)
		{
			Fighters[Index]->CombatState = Saved[Index].State;
			Fighters[Index]->KnockOutCause = Saved[Index].Cause;
			Fighters[Index]->Opponent = Saved[Index].Opponent;
		}
		return Outcome;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingCharacterCombatMidpointTest,
	"TndaFighter.Fighting.Character.CombatMidpoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFightingCharacterCombatMidpointTest::RunTest(const FString& Parameters)
{
	const AFightingPlayerCharacter* Character = GetDefault<AFightingPlayerCharacter>();
	TestFalse(TEXT("未出招時沒有 CameraShot request"), Character->GetActiveCameraShotRequest().IsActive());

	const FVector Midpoint = AFightingCharacter::CalculateCombatMidpoint(
		FVector(-120.0f, 40.0f, 10.0f),
		FVector(280.0f, -20.0f, 90.0f));

	TestTrue(TEXT("戰鬥中點會平均雙方的世界位置"), Midpoint.Equals(FVector(80.0f, 10.0f, 50.0f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingReactionMontageBlendTest,
	"TndaFighter.Fighting.Character.ReactionMontageBlend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 驗證防禦／受擊資產維持程式轉場依賴的 Blend 契約；實際命中與鎖定行為由 PIE 與 Game World scenario 驗收。 */
bool FFightingReactionMontageBlendTest::RunTest(const FString& Parameters)
{
	const UAnimMontage* DefenseMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Def.AM_Def"));
	const UAnimMontage* HitMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Hitted.AM_Hitted"));
	TestNotNull(TEXT("AM_Def 可載入"), DefenseMontage);
	TestNotNull(TEXT("AM_Hitted 可載入"), HitMontage);
	if (!IsValid(DefenseMontage) || !IsValid(HitMontage))
	{
		return false;
	}
	TestTrue(TEXT("AM_Def 使用 0.10 秒 Blend In"), FMath::IsNearlyEqual(DefenseMontage->BlendIn.GetBlendTime(), 0.10f));
	TestTrue(TEXT("AM_Def 使用 0.15 秒 Blend Out"), FMath::IsNearlyEqual(DefenseMontage->BlendOut.GetBlendTime(), 0.15f));
	TestTrue(TEXT("AM_Hitted 使用 0.10 秒 Blend In"), FMath::IsNearlyEqual(HitMontage->BlendIn.GetBlendTime(), 0.10f));
	TestTrue(TEXT("AM_Hitted 使用 0.15 秒 Blend Out"), FMath::IsNearlyEqual(HitMontage->BlendOut.GetBlendTime(), 0.15f));
	return FFightingCharacterTestAccess::VerifyUnavailableDefenseDoesNotLock(*this)
		&& FFightingCharacterTestAccess::VerifyMissingEndMontageKeepsTerminalState(*this)
		&& FFightingCharacterTestAccess::VerifyReactionEndCallbackLifecycle(*this);
}

namespace
{
	constexpr ECombatCameraShot TestShotA = static_cast<ECombatCameraShot>(200);
	constexpr ECombatCameraShot TestShotB = static_cast<ECombatCameraShot>(201);
	constexpr ECombatCameraShot TestHighPriorityShot = static_cast<ECombatCameraShot>(202);

	class FTestCameraShot final : public IFightingCameraShot
	{
	public:
		FTestCameraShot(int32 InPriority, float InArmLength, float InBlendIn, float InBlendOut)
			: Priority(InPriority), ArmLength(InArmLength), BlendIn(InBlendIn), BlendOut(InBlendOut) {}
		virtual int32 GetPriority() const override { return Priority; }
		virtual float GetBlendInDuration() const override { return BlendIn; }
		virtual float GetBlendOutDuration() const override { return BlendOut; }
		virtual FFightingCameraPose Evaluate(const FFightingCameraShotContext& Context) const override
		{
			FFightingCameraPose Pose = Context.NormalPose;
			Pose.TargetArmLength = ArmLength;
			return Pose;
		}
	private:
		int32 Priority;
		float ArmLength;
		float BlendIn;
		float BlendOut;
	};

	FFightingCameraFrameInput MakeCameraFrame()
	{
		FFightingCameraFrameInput Frame;
		Frame.PlayerLocation = FVector(0.0f, -55.0f, 0.0f);
		Frame.CpuLocation = FVector(0.0f, 55.0f, 0.0f);
		Frame.CurrentBoomRotation = FRotator(-10.0f, 0.0f, 0.0f);
		return Frame;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingCameraDirectorTest,
	"TndaFighter.Fighting.Camera.Director",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFightingCameraDirectorTest::RunTest(const FString& Parameters)
{
	const UEnum* CameraShotEnum = StaticEnum<ECombatCameraShot>();
	if (!TestNotNull(TEXT("ECombatCameraShot 已註冊反射資料"), CameraShotEnum)) { return false; }
	TestEqual(TEXT("None 固定序列化為 0"), static_cast<uint8>(ECombatCameraShot::None), static_cast<uint8>(0));
	TestEqual(TEXT("UpperBodyCloseUp 固定序列化為 1"), static_cast<uint8>(ECombatCameraShot::UpperBodyCloseUp), static_cast<uint8>(1));
	TestEqual(TEXT("CSV 使用穩定的英文 enumerator"), CameraShotEnum->GetNameStringByValue(1), FString(TEXT("UpperBodyCloseUp")));

	FFightingCameraBaseConfig Config;
	Config.DistanceInterpolationSpeed = 0.0f;
	FFightingCameraFrameInput Frame = MakeCameraFrame();
	FFightingCameraDirector Director;
	for (int32 Index = 0; Index < CameraShotEnum->NumEnums(); ++Index)
	{
		const int64 Value = CameraShotEnum->GetValueByIndex(Index);
		const ECombatCameraShot Shot = static_cast<ECombatCameraShot>(Value);
		if (Shot == ECombatCameraShot::None || Value == CameraShotEnum->GetMaxEnumValue()) { continue; }
#if WITH_EDITOR
		if (CameraShotEnum->HasMetaData(TEXT("Hidden"), Index)) { continue; }
#endif
		TestTrue(
			*FString::Printf(TEXT("正式 CameraShot %s 有對應 adapter"), *CameraShotEnum->GetNameStringByIndex(Index)),
			FFightingCameraDirectorTestAccess::IsShotRegistered(Director, Shot));
	}
	FFightingCameraPose Pose = Director.Initialize(Config, Frame);
	TestEqual(TEXT("正常構圖最小間距臂長"), Pose.TargetArmLength, 440.0f);
	Frame.PlayerShot = { static_cast<ECombatCameraShot>(255), 10, 1 };
	Pose = Director.Update(Frame, 1.0f).GetValue();
	TestEqual(TEXT("未註冊 enum 數值降級為正常構圖"), Pose.TargetArmLength, 440.0f);
	Frame.PlayerShot = { ECombatCameraShot::UpperBodyCloseUp, 3, 2 };
	Pose = Director.Update(Frame, 0.1f).GetValue();
	TestTrue(TEXT("特寫淡入中點使用 smoothstep"), FMath::IsNearlyEqual(Pose.TargetArmLength, 370.0f));
	const FFightingCameraPose PausedPose = Director.Update(Frame, 0.0f).GetValue();
	TestTrue(TEXT("暫停時轉場權重不前進"), FMath::IsNearlyEqual(PausedPose.TargetArmLength, Pose.TargetArmLength));
	Pose = Director.Update(Frame, 0.1f).GetValue();
	TestEqual(TEXT("特寫在 0.2 秒精確完成"), Pose.TargetArmLength, 300.0f);
	Frame.PlayerLocation.X = 100.0f;
	Frame.CpuLocation.X = 300.0f;
	Pose = Director.Update(Frame, 0.0f).GetValue();
	TestEqual(TEXT("效果期間焦點仍使用即時位置"), Pose.FocusLocation.X, 200.0);
	Frame.PlayerShot = {};
	Pose = Director.Update(Frame, 0.15f).GetValue();
	TestTrue(TEXT("特寫淡出中點直接混回即時正常構圖"), Pose.TargetArmLength > 300.0f);

	FFightingCameraDirector ArbitrationDirector;
	FFightingCameraDirectorTestAccess::RegisterShot(ArbitrationDirector, TestShotA, MakeUnique<FTestCameraShot>(50, 200.0f, 0.4f, 0.6f));
	FFightingCameraDirectorTestAccess::RegisterShot(ArbitrationDirector, TestShotB, MakeUnique<FTestCameraShot>(50, 800.0f, 0.2f, 0.6f));
	FFightingCameraDirectorTestAccess::RegisterShot(ArbitrationDirector, TestHighPriorityShot, MakeUnique<FTestCameraShot>(200, 1000.0f, 0.1f, 0.1f));
	Frame = MakeCameraFrame();
	ArbitrationDirector.Initialize(Config, Frame);
	Frame.PlayerShot = { TestShotA, 1, 1 };
	Pose = ArbitrationDirector.Update(Frame, 0.4f).GetValue();
	TestEqual(TEXT("第一個 test shot 完整淡入"), Pose.TargetArmLength, 200.0f);
	Frame.CpuShot = { TestShotB, 2, 1 };
	Pose = ArbitrationDirector.Update(Frame, 0.1f).GetValue();
	TestTrue(TEXT("同 Priority 較新 activation 直接 crossfade"), FMath::IsNearlyEqual(Pose.TargetArmLength, 500.0f));
	Frame.CpuShot = {};
	Pose = ArbitrationDirector.Update(Frame, 0.3f).GetValue();
	TestTrue(TEXT("B 結束後使用 B Blend Out 直接回 A"), FMath::IsNearlyEqual(Pose.TargetArmLength, 350.0f));
	Frame.CpuShot = { TestShotB, 2, 2 };
	Pose = ArbitrationDirector.Update(Frame, 0.1f).GetValue();
	TestTrue(TEXT("轉場中換目標從當前權重續接"), FMath::IsNearlyEqual(Pose.TargetArmLength, 575.0f));
	Frame.PlayerShot = { TestHighPriorityShot, 3, 2 };
	Pose = ArbitrationDirector.Update(Frame, 0.1f).GetValue();
	TestEqual(TEXT("Priority 高者勝出"), Pose.TargetArmLength, 1000.0f);

	FFightingCameraDirector SameFrameDirector;
	FFightingCameraDirectorTestAccess::RegisterShot(SameFrameDirector, TestShotA, MakeUnique<FTestCameraShot>(50, 200.0f, 0.1f, 0.1f));
	FFightingCameraDirectorTestAccess::RegisterShot(SameFrameDirector, TestShotB, MakeUnique<FTestCameraShot>(50, 800.0f, 0.1f, 0.1f));
	Frame = MakeCameraFrame();
	Frame.PlayerShot = { TestShotA, 1, 1 };
	Frame.CpuShot = { TestShotB, 2, 1 };
	Pose = SameFrameDirector.Initialize(Config, Frame);
	TestEqual(TEXT("同幀同 Priority 固定由 1P 勝出"), Pose.TargetArmLength, 200.0f);

	// 越頂離地期間鎖定角度：雙方連線轉向時 Yaw 維持目前值，焦點與臂長照常跟著雙方位置。
	FFightingCameraDirector LockDirector;
	Frame = MakeCameraFrame();
	Pose = LockDirector.Initialize(Config, Frame);
	const float InitialYaw = Pose.BoomRotation.Yaw;
	Frame.CurrentBoomRotation = Pose.BoomRotation;
	Frame.PlayerLocation = FVector(-150.0f, 0.0f, 0.0f);
	Frame.CpuLocation = FVector(150.0f, 0.0f, 0.0f);
	Frame.bLockBoomYaw = true;
	Pose = LockDirector.Update(Frame, 0.1f).GetValue();
	TestTrue(TEXT("鎖定期間連線轉 90° 仍維持 Yaw"), FMath::IsNearlyEqual(Pose.BoomRotation.Yaw, InitialYaw, 1.0e-3f));
	TestTrue(TEXT("鎖定期間臂長仍依雙方距離更新"), Pose.TargetArmLength > 440.0f);
	TestEqual(TEXT("鎖定期間焦點仍是雙方中點"), Pose.FocusLocation.X, 0.0);
	// 解除後不一次跳到新的垂直方向：以每秒 180° 追上，0.1 秒只轉 18°；追上後恢復逐幀直接對齊。
	Frame.CurrentBoomRotation = Pose.BoomRotation;
	Frame.bLockBoomYaw = false;
	Pose = LockDirector.Update(Frame, 0.1f).GetValue();
	TestTrue(TEXT("解除鎖定後限速追回，0.1 秒轉 18°"), FMath::IsNearlyEqual(FMath::Abs(FMath::FindDeltaAngleDegrees(Pose.BoomRotation.Yaw, InitialYaw)), 18.0f, 1.0e-3f));
	for (int32 Step = 0; Step < 5; ++Step)
	{
		Frame.CurrentBoomRotation = Pose.BoomRotation;
		Pose = LockDirector.Update(Frame, 0.1f).GetValue();
	}
	TestTrue(TEXT("0.5 秒內追回連線的垂直方向"), FMath::IsNearlyEqual(FMath::Abs(FMath::FindDeltaAngleDegrees(Pose.BoomRotation.Yaw, InitialYaw)), 90.0f, 1.0e-3f));
	Frame.CurrentBoomRotation = Pose.BoomRotation;
	Frame.PlayerLocation = FVector(-150.0f, -30.0f, 0.0f);
	Pose = LockDirector.Update(Frame, 0.0f).GetValue();
	TestTrue(TEXT("追上後恢復逐幀直接對齊（暫停幀也立即跟上連線）"),
		FMath::IsNearlyEqual(FMath::Abs(FMath::FindDeltaAngleDegrees(Pose.BoomRotation.Yaw, (Frame.CpuLocation - Frame.PlayerLocation).Rotation().Yaw)), 90.0f, 1.0e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingCharacterStableOpponentDirectionTest,
	"TndaFighter.Fighting.Character.StableOpponentDirection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFightingCharacterStableOpponentDirectionTest::RunTest(const FString& Parameters)
{
	FVector LastValidDirection = FVector::ZeroVector;
	TestFalse(
		TEXT("雙方水平位置完全相同且沒有歷史方向時無法分類"),
		AFightingCharacter::UpdateHorizontalOpponentDirection(
			FVector(25.0f, -40.0f, 100.0f),
			FVector(25.0f, -40.0f, -100.0f),
			LastValidDirection));
	TestTrue(TEXT("零水平距離不會建立任意方向"), LastValidDirection.IsNearlyZero());

	TestFalse(
		TEXT("尚無歷史方向且水平距離等於 10 cm 時無法分類"),
		AFightingCharacter::UpdateHorizontalOpponentDirection(
			FVector::ZeroVector,
			FVector(10.0f, 0.0f, 300.0f),
			LastValidDirection));
	TestTrue(TEXT("無效距離不會建立任意方向"), LastValidDirection.IsNearlyZero());

	TestTrue(
		TEXT("水平距離大於 10 cm 時建立正規化對手方向"),
		AFightingCharacter::UpdateHorizontalOpponentDirection(
			FVector::ZeroVector,
			FVector(0.0f, 20.0f, 300.0f),
			LastValidDirection));
	TestTrue(TEXT("對手方向只保留水平分量"), LastValidDirection.Equals(FVector::YAxisVector));

	TestTrue(
		TEXT("接近重疊時沿用最後有效方向"),
		AFightingCharacter::UpdateHorizontalOpponentDirection(
			FVector::ZeroVector,
			FVector(0.0f, -5.0f, -300.0f),
			LastValidDirection));
	TestTrue(TEXT("接近重疊不會讓方向翻轉"), LastValidDirection.Equals(FVector::YAxisVector));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingCharacterRelativeDirectionTest,
	"TndaFighter.Fighting.Character.RelativeDirection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFightingCharacterRelativeDirectionTest::RunTest(const FString& Parameters)
{
	const FVector OpponentToScreenRight = FVector::YAxisVector;
	TestEqual(
		TEXT("畫面向右且朝向對手時分類為 6"),
		AFightingCharacter::ClassifyRelativeDirection(FVector::YAxisVector, OpponentToScreenRight),
		ERelativeDirection::Forward6);
	TestEqual(
		TEXT("畫面向左且背離對手時分類為 4"),
		AFightingCharacter::ClassifyRelativeDirection(-FVector::YAxisVector, OpponentToScreenRight),
		ERelativeDirection::Backward4);
	TestEqual(
		TEXT("純畫面縱深移動分類為 Neutral"),
		AFightingCharacter::ClassifyRelativeDirection(FVector::XAxisVector, OpponentToScreenRight),
		ERelativeDirection::Neutral);
	TestEqual(
		TEXT("反向站位時畫面向左且朝向對手分類為 6"),
		AFightingCharacter::ClassifyRelativeDirection(-FVector::YAxisVector, -OpponentToScreenRight),
		ERelativeDirection::Forward6);
	TestEqual(
		TEXT("反向站位時畫面向右且背離對手分類為 4"),
		AFightingCharacter::ClassifyRelativeDirection(FVector::YAxisVector, -OpponentToScreenRight),
		ERelativeDirection::Backward4);
	TestEqual(
		TEXT("反向站位的純畫面縱深移動仍為 Neutral"),
		AFightingCharacter::ClassifyRelativeDirection(-FVector::XAxisVector, -OpponentToScreenRight),
		ERelativeDirection::Neutral);
	TestEqual(
		TEXT("分類前會移除 Z 並正規化水平向量"),
		AFightingCharacter::ClassifyRelativeDirection(
			FVector(0.0f, 100.0f, 900.0f),
			FVector(0.0f, 5.0f, -900.0f)),
		ERelativeDirection::Forward6);

	const FVector ExactPositiveThreshold(0.1, FMath::Sqrt(0.99), 0.0);
	const FVector ExactNegativeThreshold(-0.1, FMath::Sqrt(0.99), 0.0);
	const FVector OutsidePositiveThreshold(0.11, FMath::Sqrt(1.0 - FMath::Square(0.11)), 0.0);
	const FVector InsidePositiveThreshold(0.09, FMath::Sqrt(1.0 - FMath::Square(0.09)), 0.0);
	const FVector OutsideNegativeThreshold(-0.11, FMath::Sqrt(1.0 - FMath::Square(0.11)), 0.0);
	const FVector InsideNegativeThreshold(-0.09, FMath::Sqrt(1.0 - FMath::Square(0.09)), 0.0);
	TestEqual(
		TEXT("Dot Product 等於 0.1 時仍為 Neutral"),
		AFightingCharacter::ClassifyRelativeDirection(ExactPositiveThreshold, FVector::XAxisVector),
		ERelativeDirection::Neutral);
	TestEqual(
		TEXT("Dot Product 等於 -0.1 時仍為 Neutral"),
		AFightingCharacter::ClassifyRelativeDirection(ExactNegativeThreshold, FVector::XAxisVector),
		ERelativeDirection::Neutral);
	TestEqual(
		TEXT("斜向投影剛越過正門檻時為 6"),
		AFightingCharacter::ClassifyRelativeDirection(OutsidePositiveThreshold, FVector::XAxisVector),
		ERelativeDirection::Forward6);
	TestEqual(
		TEXT("斜向投影位於正門檻內時為 Neutral"),
		AFightingCharacter::ClassifyRelativeDirection(InsidePositiveThreshold, FVector::XAxisVector),
		ERelativeDirection::Neutral);
	TestEqual(
		TEXT("斜向投影剛越過負門檻時為 4"),
		AFightingCharacter::ClassifyRelativeDirection(OutsideNegativeThreshold, FVector::XAxisVector),
		ERelativeDirection::Backward4);
	TestEqual(
		TEXT("斜向投影位於負門檻內時為 Neutral"),
		AFightingCharacter::ClassifyRelativeDirection(InsideNegativeThreshold, FVector::XAxisVector),
		ERelativeDirection::Neutral);
	TestEqual(
		TEXT("無移動方向時為 Neutral"),
		AFightingCharacter::ClassifyRelativeDirection(FVector::ZeroVector, OpponentToScreenRight),
		ERelativeDirection::Neutral);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingAirborneCrossedTest,
	"TndaFighter.Fighting.Character.AirborneCrossed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** 「越過」純規則（ADR-0009）：對手方向與起跳面向相反才算越過；同向、垂直與零向量都不算。 */
bool FFightingAirborneCrossedTest::RunTest(const FString& Parameters)
{
	const FVector Takeoff(0.0, 1.0, 0.0);
	TestTrue(TEXT("對手在起跳方向的反方向為越過"), AFightingCharacter::IsCrossed(Takeoff, FVector(0.0, -1.0, 0.0)));
	TestTrue(TEXT("斜後方也算越過"), AFightingCharacter::IsCrossed(Takeoff, FVector(0.5, -0.5, 0.0)));
	TestFalse(TEXT("對手仍在前方未越過"), AFightingCharacter::IsCrossed(Takeoff, FVector(0.0, 1.0, 0.0)));
	TestFalse(TEXT("正側方不算越過"), AFightingCharacter::IsCrossed(Takeoff, FVector(1.0, 0.0, 0.0)));
	TestFalse(TEXT("只有高度差不算越過"), AFightingCharacter::IsCrossed(Takeoff, FVector(0.0, 0.0, -1.0)));
	TestFalse(TEXT("零起跳方向不算越過"), AFightingCharacter::IsCrossed(FVector::ZeroVector, FVector(0.0, -1.0, 0.0)));
	TestFalse(TEXT("零對手方向不算越過"), AFightingCharacter::IsCrossed(Takeoff, FVector::ZeroVector));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingAirborneLandingTest,
	"TndaFighter.Fighting.Character.AirborneLanding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** 越頂落地重疊時的分開落點：推到重疊較少的一側並恰好接觸；完全重合視為未過中心、退回起跳側；另一側供牆擋住時使用。 */
bool FFightingAirborneLandingTest::RunTest(const FString& Parameters)
{
	const FVector Opponent(0.0, 0.0, 100.0);
	const FVector Takeoff(-100.0, 0.0, 100.0);
	constexpr float Contact = 70.0f;
	FVector Primary;
	FVector Alternate;
	TestTrue(TEXT("已過中心仍重疊需要分開"), AFightingCharacter::ResolveAirborneLandingTargets(FVector(30.0, 0.0, 140.0), Opponent, Takeoff, Contact, Primary, Alternate));
	TestTrue(TEXT("已過中心推到對手身後並恰好接觸"), Primary.Equals(FVector(70.0, 0.0, 140.0), 1.0e-3));
	TestTrue(TEXT("另一側為起跳側"), Alternate.Equals(FVector(-70.0, 0.0, 140.0), 1.0e-3));
	TestTrue(TEXT("未過中心也需要分開"), AFightingCharacter::ResolveAirborneLandingTargets(FVector(-20.0, 0.0, 100.0), Opponent, Takeoff, Contact, Primary, Alternate));
	TestTrue(TEXT("未過中心退回起跳側"), Primary.Equals(FVector(-70.0, 0.0, 100.0), 1.0e-3));
	TestTrue(TEXT("未過中心的另一側為對手身後"), Alternate.Equals(FVector(70.0, 0.0, 100.0), 1.0e-3));
	TestTrue(TEXT("完全重合也需要分開"), AFightingCharacter::ResolveAirborneLandingTargets(FVector(0.0, 0.0, 100.0), Opponent, Takeoff, Contact, Primary, Alternate));
	TestTrue(TEXT("完全重合視為未過中心，退回起跳側"), Primary.Equals(FVector(-70.0, 0.0, 100.0), 1.0e-3));
	TestTrue(TEXT("側向偏移沿雙方連線分開"), AFightingCharacter::ResolveAirborneLandingTargets(FVector(30.0, 40.0, 100.0), Opponent, Takeoff, Contact, Primary, Alternate)
		&& Primary.Equals(FVector(42.0, 56.0, 100.0), 1.0e-3) && Alternate.Equals(FVector(-42.0, -56.0, 100.0), 1.0e-3));
	TestFalse(TEXT("已恰好接觸不需分開"), AFightingCharacter::ResolveAirborneLandingTargets(FVector(70.0, 0.0, 100.0), Opponent, Takeoff, Contact, Primary, Alternate));
	TestFalse(TEXT("未重疊不需分開"), AFightingCharacter::ResolveAirborneLandingTargets(FVector(-120.0, 5.0, 100.0), Opponent, Takeoff, Contact, Primary, Alternate));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingRingOutRuleTest,
	"TndaFighter.Fighting.Character.RingOutRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** 出界純規則：只有站穩在戰鬥區域以外、且勝負未定時才出界。 */
bool FFightingRingOutRuleTest::RunTest(const FString& Parameters)
{
	constexpr ECombatState Neutral = ECombatState::Neutral;
	TestTrue(TEXT("站穩在場外即出界"), AFightingCharacter::ShouldRingOut(true, false, Neutral, Neutral));
	TestTrue(TEXT("攻擊中或硬直中站穩在場外也出界"), AFightingCharacter::ShouldRingOut(true, false, ECombatState::Attacking, ECombatState::Hitstun)
		&& AFightingCharacter::ShouldRingOut(true, false, ECombatState::Blockstun, ECombatState::Attacking));
	TestFalse(TEXT("站在戰鬥區域不出界"), AFightingCharacter::ShouldRingOut(true, true, Neutral, Neutral));
	TestFalse(TEXT("空中已在場外但未著地不出界"), AFightingCharacter::ShouldRingOut(false, false, Neutral, Neutral));
	TestFalse(TEXT("自己已擊倒不再判定"), AFightingCharacter::ShouldRingOut(true, false, ECombatState::KnockedOut, Neutral));
	TestFalse(TEXT("自己已勝利不再判定"), AFightingCharacter::ShouldRingOut(true, false, ECombatState::Victory, ECombatState::KnockedOut));
	TestFalse(TEXT("對手已擊倒後出界不翻盤"), AFightingCharacter::ShouldRingOut(true, false, Neutral, ECombatState::KnockedOut));
	TestFalse(TEXT("對手已勝利後不再判定"), AFightingCharacter::ShouldRingOut(true, false, Neutral, ECombatState::Victory));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingRingOutOutcomeTest,
	"TndaFighter.Fighting.Character.RingOutOutcome",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 出界與 HP 歸零共用延後套用：單方出界對手勝利；同幀雙方出界、或一方出界一方歸零，都沒有勝方。 */
bool FFightingRingOutOutcomeTest::RunTest(const FString& Parameters)
{
	using FAccess = FFightingCharacterTestAccess;
	constexpr EFightingKnockOutCause RingOut = EFightingKnockOutCause::RingOut;
	constexpr EFightingKnockOutCause Depleted = EFightingKnockOutCause::Depleted;

	const FAccess::FMatchOutcome Single = FAccess::ResolveOneFrame(*this, { RingOut }, {});
	TestEqual(TEXT("單方出界進入擊倒"), Single.Player, ECombatState::KnockedOut);
	TestEqual(TEXT("出界成因為 RingOut"), Single.PlayerCause, RingOut);
	TestEqual(TEXT("對手出界後進入勝利"), Single.Cpu, ECombatState::Victory);
	TestEqual(TEXT("勝方沒有擊倒成因"), Single.CpuCause, EFightingKnockOutCause::None);

	const FAccess::FMatchOutcome Both = FAccess::ResolveOneFrame(*this, { RingOut }, { RingOut });
	TestTrue(TEXT("同幀雙方出界都擊倒、沒有勝方"), Both.Player == ECombatState::KnockedOut && Both.Cpu == ECombatState::KnockedOut);

	const FAccess::FMatchOutcome Mixed = FAccess::ResolveOneFrame(*this, { RingOut }, { Depleted });
	TestTrue(TEXT("同幀一方出界一方歸零都擊倒、沒有勝方"), Mixed.Player == ECombatState::KnockedOut && Mixed.Cpu == ECombatState::KnockedOut);
	TestTrue(TEXT("各自保留成因"), Mixed.PlayerCause == RingOut && Mixed.CpuCause == Depleted);

	const FAccess::FMatchOutcome First = FAccess::ResolveOneFrame(*this, { Depleted, RingOut }, {});
	TestEqual(TEXT("同幀歸零與出界都成立時保留先排入的成因"), First.PlayerCause, Depleted);
	return true;
}

#endif
