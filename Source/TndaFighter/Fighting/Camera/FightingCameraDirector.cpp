// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "Fighting/Camera/FightingCameraDirector.h"

#include "Fighting/Camera/FightingCameraShake.h"
#include "Fighting/Camera/FightingCameraShot.h"
#include "TndaFighter.h"

namespace
{
	/**
	 * 離地軌跡鎖定解除後追回正常構圖 Yaw 的最大角速度（度／秒）。鎖定期間雙方連線可能轉了數十度，
	 * 直接套用會在一幀內急甩；每秒 180°（60 FPS 每幀 3°）低於一般縱深移動貼身繞行約每幀 5.5° 的轉速。
	 */
	constexpr float LockedYawRecoveryDegreesPerSecond = 180.0f;

	enum class EFightingCameraShotSource : uint8
	{
		Normal,
		Player,
		Cpu
	};

	struct FFightingCameraShotKey
	{
		ECombatCameraShot Shot = ECombatCameraShot::None;
		EFightingCameraShotSource Source = EFightingCameraShotSource::Normal;
		uint32 ActivationSerial = 0;

		bool operator==(const FFightingCameraShotKey& Other) const
		{
			return Shot == Other.Shot && Source == Other.Source && ActivationSerial == Other.ActivationSerial;
		}

		friend uint32 GetTypeHash(const FFightingCameraShotKey& Key)
		{
			return HashCombine(
				HashCombine(GetTypeHash(static_cast<uint8>(Key.Shot)), GetTypeHash(static_cast<uint8>(Key.Source))),
				GetTypeHash(Key.ActivationSerial));
		}
	};

	const FFightingCameraShotKey NormalShotKey;

	struct FObservedShot
	{
		ECombatCameraShot Shot = ECombatCameraShot::None;
		uint32 ActivationSerial = 0;
		uint64 ObservationOrder = 0;
	};

	struct FShotCandidate
	{
		FFightingCameraShotKey Key;
		const IFightingCameraShot* Shot = nullptr;
		uint64 ObservationOrder = 0;
		bool bNewThisFrame = false;
	};

	float SmoothStep(float Value)
	{
		const float Clamped = FMath::Clamp(Value, 0.0f, 1.0f);
		return Clamped * Clamped * (3.0f - 2.0f * Clamped);
	}

	float MapNormalCameraDistance(
		float FighterDistance,
		float MinFighterDistance,
		float MaxFighterDistance,
		float MinCameraDistance,
		float MaxCameraDistance)
	{
		return FMath::GetMappedRangeValueClamped(
			FVector2D(MinFighterDistance, FMath::Max(MinFighterDistance + KINDA_SMALL_NUMBER, MaxFighterDistance)),
			FVector2D(MinCameraDistance, FMath::Max(MinCameraDistance, MaxCameraDistance)),
			FighterDistance);
	}

	float MapUpperBodyCloseUpCameraDistance(
		float FighterDistance,
		float MinFighterDistance,
		float MaxFighterDistance)
	{
		return FMath::GetMappedRangeValueClamped(
			FVector2D(MinFighterDistance, FMath::Max(MinFighterDistance + KINDA_SMALL_NUMBER, MaxFighterDistance)),
			FVector2D(300.0f, 760.0f),
			FighterDistance);
	}

	class FUpperBodyCloseUpCameraShot final : public IFightingCameraShot
	{
	public:
		virtual int32 GetPriority() const override { return 100; }
		virtual float GetBlendInDuration() const override { return 0.2f; }
		virtual float GetBlendOutDuration() const override { return 0.3f; }
		virtual FFightingCameraPose Evaluate(const FFightingCameraShotContext& Context) const override
		{
			FFightingCameraPose Pose = Context.NormalPose;
			Pose.FocusLocation.Z = FMath::Clamp(
				(Context.Frame.PlayerLocation.Z + Context.Frame.CpuLocation.Z) * 0.5f + 70.0f,
				Context.InitialFocusZ - Context.BaseConfig.MaxVerticalFocusOffset,
				Context.InitialFocusZ + Context.BaseConfig.MaxVerticalFocusOffset);
			Pose.TargetArmLength = MapUpperBodyCloseUpCameraDistance(
				Context.FighterDistance,
				Context.BaseConfig.MinFighterDistance,
				Context.BaseConfig.MaxFighterDistance);
			return Pose;
		}
	};
}

class FFightingCameraDirector::FImpl
{
public:
	FImpl()
	{
		RegisterShot(ECombatCameraShot::UpperBodyCloseUp, MakeUnique<FUpperBodyCloseUpCameraShot>());
	}

	FFightingCameraPose Initialize(const FFightingCameraBaseConfig& InBaseConfig, const FFightingCameraFrameInput& InitialFrame)
	{
		BaseConfig = InBaseConfig;
		SanitizeBaseConfig();
		InitialFocusZ = (InitialFrame.PlayerLocation.Z + InitialFrame.CpuLocation.Z) * 0.5f + BaseConfig.FocusHeight;
		SmoothedNormalArmLength = MapNormalCameraDistance(
			FVector::Dist2D(InitialFrame.PlayerLocation, InitialFrame.CpuLocation),
			BaseConfig.MinFighterDistance,
			BaseConfig.MaxFighterDistance,
			BaseConfig.MinCameraDistance,
			BaseConfig.MaxCameraDistance);
		// 重新初始化代表新的起始構圖，不延續上一段離地軌跡解除後的限速追回。
		bRecoveringLockedYaw = false;
		bInitialized = true;
		// 初始序號只作為比對基準，不代表新事件；重新初始化也清掉進行中的震動。
		ObservedPlayerShakeSerial = InitialFrame.PlayerShakeSerial;
		ObservedCpuShakeSerial = InitialFrame.CpuShakeSerial;
		Shake.End();

		const FShotCandidate Winner = ChooseWinner(InitialFrame);
		TargetKey = Winner.Shot ? Winner.Key : NormalShotKey;
		CurrentWeights.Reset();
		CurrentWeights.Add(TargetKey, 1.0f);
		return EvaluatePose(InitialFrame, 0.0f);
	}

	TOptional<FFightingCameraPose> Update(const FFightingCameraFrameInput& Frame, float DeltaSeconds)
	{
		if (!bInitialized)
		{
			return NullOpt;
		}

		const float SafeDeltaSeconds = FMath::Max(0.0f, DeltaSeconds);
		const FShotCandidate Winner = ChooseWinner(Frame);
		const FFightingCameraShotKey NewTarget = Winner.Shot ? Winner.Key : NormalShotKey;
		if (!(NewTarget == TargetKey))
		{
			BeginTransition(Frame, NewTarget);
		}
		AdvanceTransition(SafeDeltaSeconds);
		UpdateShake(Frame, SafeDeltaSeconds);
		return EvaluatePose(Frame, SafeDeltaSeconds);
	}

#if WITH_DEV_AUTOMATION_TESTS
	void RegisterTestShot(ECombatCameraShot Shot, TUniquePtr<IFightingCameraShot> Adapter)
	{
		RegisterShot(Shot, MoveTemp(Adapter));
	}

	bool IsShotRegistered(ECombatCameraShot Shot) const
	{
		return ShotAdapters.Contains(Shot);
	}
#endif

private:
	void RegisterShot(ECombatCameraShot Shot, TUniquePtr<IFightingCameraShot> Adapter)
	{
		check(Shot != ECombatCameraShot::None);
		check(Adapter);
		check(!ShotAdapters.Contains(Shot));
		ShotAdapters.Add(Shot, MoveTemp(Adapter));
	}

	const IFightingCameraShot* FindShot(ECombatCameraShot Shot) const
	{
		const TUniquePtr<IFightingCameraShot>* Adapter = ShotAdapters.Find(Shot);
		return Adapter ? Adapter->Get() : nullptr;
	}

	void SanitizeBaseConfig()
	{
		BaseConfig.MinCameraDistance = FMath::Max(100.0f, BaseConfig.MinCameraDistance);
		BaseConfig.MaxCameraDistance = FMath::Max(BaseConfig.MinCameraDistance, BaseConfig.MaxCameraDistance);
		BaseConfig.MinFighterDistance = FMath::Max(0.0f, BaseConfig.MinFighterDistance);
		BaseConfig.MaxFighterDistance = FMath::Max(BaseConfig.MinFighterDistance + KINDA_SMALL_NUMBER, BaseConfig.MaxFighterDistance);
		BaseConfig.DistanceInterpolationSpeed = FMath::Max(0.0f, BaseConfig.DistanceInterpolationSpeed);
		BaseConfig.MaxVerticalFocusOffset = FMath::Max(0.0f, BaseConfig.MaxVerticalFocusOffset);
		BaseConfig.FieldOfView = FMath::Clamp(BaseConfig.FieldOfView, 5.0f, 170.0f);
	}

	FShotCandidate Observe(
		const FFightingCameraShotRequest& Request,
		EFightingCameraShotSource Source,
		FObservedShot& Observation)
	{
		if (!Request.IsActive())
		{
			return FShotCandidate();
		}

		const bool bNew = Observation.Shot != Request.Shot || Observation.ActivationSerial != Request.ActivationSerial;
		if (bNew)
		{
			Observation.Shot = Request.Shot;
			Observation.ActivationSerial = Request.ActivationSerial;
			Observation.ObservationOrder = ++NextObservationOrder;
		}

		const IFightingCameraShot* Shot = FindShot(Request.Shot);
		if (!Shot)
		{
#if !WITH_EDITOR
			const uint8 ShotValue = static_cast<uint8>(Request.Shot);
			if (!WarnedUnknownShots.Contains(ShotValue))
			{
				WarnedUnknownShots.Add(ShotValue);
				UE_LOG(LogTndaFighter, Warning, TEXT("Unregistered fighting camera shot value %u for command %d; using None."),
					ShotValue, Request.CommandId);
			}
#endif
			return FShotCandidate();
		}

		return { { Request.Shot, Source, Request.ActivationSerial }, Shot, Observation.ObservationOrder, bNew };
	}

	FShotCandidate ChooseWinner(const FFightingCameraFrameInput& Frame)
	{
		// CPU 先觀察、Player 後觀察；同幀同 Priority 的明確規則仍在下方判斷，不依呼叫順序碰運氣。
		const FShotCandidate Cpu = Observe(Frame.CpuShot, EFightingCameraShotSource::Cpu, CpuObservation);
		const FShotCandidate Player = Observe(Frame.PlayerShot, EFightingCameraShotSource::Player, PlayerObservation);
		if (!Cpu.Shot) { return Player; }
		if (!Player.Shot) { return Cpu; }
		if (Player.Shot->GetPriority() != Cpu.Shot->GetPriority())
		{
			return Player.Shot->GetPriority() > Cpu.Shot->GetPriority() ? Player : Cpu;
		}
		if (Player.bNewThisFrame && Cpu.bNewThisFrame)
		{
			return Player;
		}
		return Player.ObservationOrder >= Cpu.ObservationOrder ? Player : Cpu;
	}

	bool IsStillRequested(const FFightingCameraFrameInput& Frame, const FFightingCameraShotKey& Key) const
	{
		const FFightingCameraShotRequest* Request = nullptr;
		if (Key.Source == EFightingCameraShotSource::Player) { Request = &Frame.PlayerShot; }
		else if (Key.Source == EFightingCameraShotSource::Cpu) { Request = &Frame.CpuShot; }
		return Request && Request->IsActive() && Request->Shot == Key.Shot && Request->ActivationSerial == Key.ActivationSerial;
	}

	void BeginTransition(const FFightingCameraFrameInput& Frame, const FFightingCameraShotKey& NewTarget)
	{
		TransitionStartWeights = CurrentWeights;
		TransitionProgress = 0.0f;

		const IFightingCameraShot* OldShot = FindShot(TargetKey.Shot);
		const IFightingCameraShot* NewShot = FindShot(NewTarget.Shot);
		if (TargetKey == NormalShotKey)
		{
			TransitionDuration = NewShot ? NewShot->GetBlendInDuration() : 0.0f;
		}
		else if (!IsStillRequested(Frame, TargetKey) || NewTarget == NormalShotKey)
		{
			TransitionDuration = OldShot ? OldShot->GetBlendOutDuration() : 0.0f;
		}
		else
		{
			TransitionDuration = NewShot ? NewShot->GetBlendInDuration() : 0.0f;
		}
		TargetKey = NewTarget;
		RebuildWeights();
	}

	void AdvanceTransition(float DeltaSeconds)
	{
		if (TransitionStartWeights.IsEmpty())
		{
			CurrentWeights.Reset();
			CurrentWeights.Add(TargetKey, 1.0f);
			return;
		}
		if (DeltaSeconds > 0.0f)
		{
			TransitionProgress = TransitionDuration <= KINDA_SMALL_NUMBER
				? 1.0f
				: FMath::Min(1.0f, TransitionProgress + DeltaSeconds / TransitionDuration);
		}
		RebuildWeights();
		if (TransitionProgress >= 1.0f)
		{
			TransitionStartWeights.Reset();
		}
	}

	void RebuildWeights()
	{
		const float Alpha = SmoothStep(TransitionDuration <= KINDA_SMALL_NUMBER ? 1.0f : TransitionProgress);
		CurrentWeights.Reset();
		for (const auto& Pair : TransitionStartWeights)
		{
			const float Weight = Pair.Value * (1.0f - Alpha);
			if (Weight > KINDA_SMALL_NUMBER) { CurrentWeights.Add(Pair.Key, Weight); }
		}
		CurrentWeights.FindOrAdd(TargetKey) += Alpha;
	}

	FFightingCameraPose BuildNormalPose(const FFightingCameraFrameInput& Frame, float DeltaSeconds)
	{
		const float FighterDistance = FVector::Dist2D(Frame.PlayerLocation, Frame.CpuLocation);
		const float DesiredArmLength = MapNormalCameraDistance(
			FighterDistance,
			BaseConfig.MinFighterDistance,
			BaseConfig.MaxFighterDistance,
			BaseConfig.MinCameraDistance,
			BaseConfig.MaxCameraDistance);
		SmoothedNormalArmLength = BaseConfig.DistanceInterpolationSpeed <= KINDA_SMALL_NUMBER
			? DesiredArmLength
			: FMath::FInterpTo(SmoothedNormalArmLength, DesiredArmLength, DeltaSeconds, BaseConfig.DistanceInterpolationSpeed);

		FFightingCameraPose Pose;
		Pose.FocusLocation = (Frame.PlayerLocation + Frame.CpuLocation) * 0.5f;
		Pose.FocusLocation.Z = FMath::Clamp(
			Pose.FocusLocation.Z + BaseConfig.FocusHeight,
			InitialFocusZ - BaseConfig.MaxVerticalFocusOffset,
			InitialFocusZ + BaseConfig.MaxVerticalFocusOffset);

		FVector FighterAxis = Frame.CpuLocation - Frame.PlayerLocation;
		FighterAxis.Z = 0.0f;
		Pose.BoomRotation = Frame.CurrentBoomRotation;
		if (!FighterAxis.IsNearlyZero())
		{
			const float AxisYaw = FighterAxis.Rotation().Yaw;
			const float FirstYaw = AxisYaw - 90.0f;
			const float OtherYaw = AxisYaw + 90.0f;
			const float CurrentYaw = Frame.CurrentBoomRotation.Yaw;
			const float DesiredYaw = FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentYaw, FirstYaw))
				<= FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentYaw, OtherYaw)) ? FirstYaw : OtherYaw;
			Pose.BoomRotation = FRotator(BaseConfig.FixedRotation.Pitch, DesiredYaw, BaseConfig.FixedRotation.Roll);
		}
		Pose.TargetArmLength = SmoothedNormalArmLength;
		Pose.FieldOfView = BaseConfig.FieldOfView;
		return Pose;
	}

	FFightingCameraPose EvaluatePose(const FFightingCameraFrameInput& Frame, float DeltaSeconds)
	{
		const FFightingCameraPose NormalPose = BuildNormalPose(Frame, DeltaSeconds);
		const FFightingCameraShotContext Context
		{
			BaseConfig,
			Frame,
			NormalPose,
			InitialFocusZ,
			FVector::Dist2D(Frame.PlayerLocation, Frame.CpuLocation)
		};

		FFightingCameraPose Result;
		Result.FocusLocation = FVector::ZeroVector;
		Result.TargetArmLength = 0.0f;
		Result.FieldOfView = 0.0f;
		FVector4 QuaternionSum(0.0f, 0.0f, 0.0f, 0.0f);
		const FQuat Reference = NormalPose.BoomRotation.Quaternion();
		float TotalWeight = 0.0f;
		for (const auto& Pair : CurrentWeights)
		{
			if (Pair.Value <= KINDA_SMALL_NUMBER) { continue; }
			const IFightingCameraShot* Shot = FindShot(Pair.Key.Shot);
			if (Pair.Key.Shot != ECombatCameraShot::None && !Shot) { continue; }
			const FFightingCameraPose Pose = Shot ? Shot->Evaluate(Context) : NormalPose;
			const float Weight = Pair.Value;
			Result.FocusLocation += Pose.FocusLocation * Weight;
			Result.TargetArmLength += Pose.TargetArmLength * Weight;
			Result.FieldOfView += Pose.FieldOfView * Weight;
			FQuat Rotation = Pose.BoomRotation.Quaternion();
			if ((Rotation | Reference) < 0.0f) { Rotation *= -1.0f; }
			QuaternionSum += FVector4(Rotation.X, Rotation.Y, Rotation.Z, Rotation.W) * Weight;
			TotalWeight += Weight;
		}

		if (TotalWeight <= KINDA_SMALL_NUMBER)
		{
			Result = NormalPose;
		}
		else
		{
			Result.FocusLocation /= TotalWeight;
			Result.TargetArmLength /= TotalWeight;
			Result.FieldOfView /= TotalWeight;
			FQuat Rotation(QuaternionSum.X, QuaternionSum.Y, QuaternionSum.Z, QuaternionSum.W);
			Rotation.Normalize();
			Result.BoomRotation = Rotation.Rotator();
		}
		// 離地軌跡期間只鎖 Yaw，放在所有構圖混合之後，任何主構圖都不能在越過瞬間轉動鏡頭。
		// 解除後以限速追回，追上才恢復逐幀直接對齊；暫停（DeltaSeconds 為 0）時追回也暫停。
		if (Frame.bLockBoomYaw)
		{
			Result.BoomRotation.Yaw = Frame.CurrentBoomRotation.Yaw;
			bRecoveringLockedYaw = true;
		}
		else if (bRecoveringLockedYaw)
		{
			const float Remaining = FMath::FindDeltaAngleDegrees(Frame.CurrentBoomRotation.Yaw, Result.BoomRotation.Yaw);
			const float MaxStep = LockedYawRecoveryDegreesPerSecond * FMath::Max(DeltaSeconds, 0.0f);
			if (FMath::Abs(Remaining) <= MaxStep)
			{
				bRecoveringLockedYaw = false;
			}
			else
			{
				Result.BoomRotation.Yaw = Frame.CurrentBoomRotation.Yaw + FMath::Sign(Remaining) * MaxStep;
			}
		}

		// 命中震動：在所有構圖混合與 Yaw 鎖定之後、SanitizePose 之前加入。以最終 BoomRotation 把相機本地右方向的偏移
		// 轉成世界方向，只加到 FocusLocation；Result 每幀從角色位置重新計算，偏移不會累積到下一幀（Week 08 移植）。
		const FVector LocalShakeOffset = Shake.GetLocalOffset();
		if (!LocalShakeOffset.IsZero())
		{
			Result.FocusLocation += Result.BoomRotation.RotateVector(LocalShakeOffset);
		}

		SanitizePose(Result, NormalPose);
		return Result;
	}

	void UpdateShake(const FFightingCameraFrameInput& Frame, float DeltaSeconds)
	{
		// 序號與上次觀察值不同就代表有新的有效命中；用「不同」而非「較大」，序號回繞時也不會漏判。
		const bool bPlayerShake = Frame.PlayerShakeSerial != ObservedPlayerShakeSerial;
		const bool bCpuShake = Frame.CpuShakeSerial != ObservedCpuShakeSerial;
		ObservedPlayerShakeSerial = Frame.PlayerShakeSerial;
		ObservedCpuShakeSerial = Frame.CpuShakeSerial;
		if (bPlayerShake || bCpuShake)
		{
			// 同一幀雙方都觸發時只重新啟動一次；本幀從 0 秒開始，偏移為 0。
			Shake.Init();
		}
		else
		{
			Shake.Tick(DeltaSeconds);
		}
	}

	void SanitizePose(FFightingCameraPose& Pose, const FFightingCameraPose& FallbackPose) const
	{
		if (Pose.FocusLocation.ContainsNaN()) { Pose.FocusLocation = FallbackPose.FocusLocation; }
		Pose.FocusLocation.Z = FMath::Clamp(
			Pose.FocusLocation.Z,
			InitialFocusZ - BaseConfig.MaxVerticalFocusOffset,
			InitialFocusZ + BaseConfig.MaxVerticalFocusOffset);
		if (Pose.BoomRotation.ContainsNaN()) { Pose.BoomRotation = FallbackPose.BoomRotation; }
		if (!FMath::IsFinite(Pose.TargetArmLength)) { Pose.TargetArmLength = FallbackPose.TargetArmLength; }
		if (!FMath::IsFinite(Pose.FieldOfView)) { Pose.FieldOfView = FallbackPose.FieldOfView; }
		Pose.TargetArmLength = FMath::Max(100.0f, Pose.TargetArmLength);
		Pose.FieldOfView = FMath::Clamp(Pose.FieldOfView, 5.0f, 170.0f);
	}

	TMap<ECombatCameraShot, TUniquePtr<IFightingCameraShot>> ShotAdapters;
	FFightingCameraBaseConfig BaseConfig;
	FObservedShot PlayerObservation;
	FObservedShot CpuObservation;
	uint64 NextObservationOrder = 0;
	FFightingCameraShotKey TargetKey;
	TMap<FFightingCameraShotKey, float> CurrentWeights;
	TMap<FFightingCameraShotKey, float> TransitionStartWeights;
	float TransitionProgress = 1.0f;
	float TransitionDuration = 0.0f;
	float InitialFocusZ = 0.0f;
	float SmoothedNormalArmLength = 100.0f;
	/** 離地軌跡鎖定剛解除、Yaw 仍在限速追回正常構圖；追上後清除。 */
	bool bRecoveringLockedYaw = false;
	bool bInitialized = false;
	TSet<uint8> WarnedUnknownShots;
	/** 命中震動；計時與公式全部封裝在 FFightingCameraShake，Director 只負責 Init／Tick／End 與合成。 */
	FFightingCameraShake Shake;
	/** 上次觀察到的雙方震動序號。 */
	uint32 ObservedPlayerShakeSerial = 0;
	uint32 ObservedCpuShakeSerial = 0;
};

FFightingCameraDirector::FFightingCameraDirector()
	: Impl(MakeUnique<FImpl>())
{
}

FFightingCameraDirector::~FFightingCameraDirector() = default;

FFightingCameraPose FFightingCameraDirector::Initialize(
	const FFightingCameraBaseConfig& BaseConfig,
	const FFightingCameraFrameInput& InitialFrame)
{
	return Impl->Initialize(BaseConfig, InitialFrame);
}

TOptional<FFightingCameraPose> FFightingCameraDirector::Update(
	const FFightingCameraFrameInput& FrameInput,
	float DeltaSeconds)
{
	return Impl->Update(FrameInput, DeltaSeconds);
}

#if WITH_DEV_AUTOMATION_TESTS
void FFightingCameraDirector::RegisterTestShot(ECombatCameraShot Shot, TUniquePtr<IFightingCameraShot> Adapter)
{
	Impl->RegisterTestShot(Shot, MoveTemp(Adapter));
}

bool FFightingCameraDirector::IsShotRegistered(ECombatCameraShot Shot) const
{
	return Impl->IsShotRegistered(Shot);
}
#endif
