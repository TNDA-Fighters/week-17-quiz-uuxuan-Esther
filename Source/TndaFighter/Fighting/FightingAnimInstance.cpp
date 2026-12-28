// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingAnimInstance.h"

#include "FightingCharacter.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "KismetAnimationLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
	constexpr double ShouldMoveSpeedThreshold = 3.0;
	// 平滑追向尾端的微小角差不應讓腳步動畫一直播放。
	constexpr double TurningYawSpeedThreshold = 1.0;

	/** 以最短角差計算度／秒，避免跨越正負 180 度時跳值；第一筆與無效時間不產生轉向。 */
	double CalculateYawSpeed(double PreviousYaw, double CurrentYaw, float DeltaSeconds, bool bHasPreviousYaw)
	{
		return bHasPreviousYaw && DeltaSeconds > UE_SMALL_NUMBER
			? FMath::FindDeltaAngleDegrees(PreviousYaw, CurrentYaw) / DeltaSeconds
			: 0.0;
	}

	/**
	 * 移動輸入優先沿用既有受阻補償；受阻判斷刻意使用三維實際速度。
	 * 呼叫端確認一般地面原地轉向後才提供 TurningAnimationVelocity；沒有輸入也沒有轉向
	 * 補償時保留實際速度，避免停止操作後仍播放合成步行動畫。
	 */
	FVector SelectAnimationVelocity(
		const FVector& ActualVelocity,
		const FVector& Acceleration,
		const double BlockedMovementAnimationSpeed,
		const FVector& TurningAnimationVelocity)
	{
		const bool bHasMovementInput = !Acceleration.IsNearlyZero();
		if (bHasMovementInput && ActualVelocity.Size() <= BlockedMovementAnimationSpeed)
		{
			return Acceleration.GetSafeNormal() * BlockedMovementAnimationSpeed;
		}

		if (!bHasMovementInput && !TurningAnimationVelocity.IsNearlyZero())
		{
			return TurningAnimationVelocity;
		}

		return ActualVelocity;
	}

	/** 計算 BlendSpace 使用的水平速度，垂直跳躍或落下速度不得影響地面動畫。 */
	double CalculateGroundSpeed(const FVector& AnimationVelocity)
	{
		return AnimationVelocity.Size2D();
	}

	/**
	 * 計算動畫速度相對角色面向的方向；orient-to-movement 模式限制側向角度，
	 * strafe 模式則保留 Unreal 標準方向的完整範圍。
	 */
	double CalculateMovementDirection(
		const FVector& AnimationVelocity,
		const FRotator& ActorRotation,
		const bool bOrientRotationToMovement)
	{
		const double RawDirection = UKismetAnimationLibrary::CalculateDirection(AnimationVelocity, ActorRotation);
		return bOrientRotationToMovement ? FMath::Clamp(RawDirection, -45.0, 45.0) : RawDirection;
	}
}

void UFightingAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	CacheOwnerReferences();
}

void UFightingAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!IsValid(OwningCharacter) || !IsValid(CharacterMovement) || TryGetPawnOwner() != OwningCharacter)
	{
		CacheOwnerReferences();
	}

	if (!IsValid(OwningCharacter) || !IsValid(CharacterMovement))
	{
		return;
	}

	const FVector ActualVelocity = CharacterMovement->Velocity;
	const FVector Acceleration = CharacterMovement->GetCurrentAcceleration();
	const bool bHasMovementInput = !Acceleration.IsNearlyZero();
	const FRotator ActorRotation = OwningCharacter->GetActorRotation();
	const double YawSpeed = CalculateYawSpeed(PreviousActorYaw, ActorRotation.Yaw, DeltaSeconds, bHasPreviousActorYaw);
	PreviousActorYaw = ActorRotation.Yaw;
	bHasPreviousActorYaw = true;

	// 沿用 Gameplay 的一般地面資格，避免空中、Montage 或 Root Motion 期間混入合成步行。
	const AFightingCharacter* Fighter = Cast<AFightingCharacter>(OwningCharacter);
	const bool bIsTurningInPlace = IsValid(Fighter) && Fighter->IsInNormalGroundState()
		&& !bHasMovementInput && ActualVelocity.Size2D() <= ShouldMoveSpeedThreshold
		&& FMath::Abs(YawSpeed) > TurningYawSpeedThreshold;
	const FVector TurningAnimationVelocity = bIsTurningInPlace
		? ActorRotation.Vector().GetSafeNormal2D() * TurningAnimationSpeed
		: FVector::ZeroVector;

	AnimationVelocity = SelectAnimationVelocity(ActualVelocity, Acceleration, BlockedMovementAnimationSpeed, TurningAnimationVelocity);
	GroundSpeed = CalculateGroundSpeed(AnimationVelocity);
	bShouldMove = GroundSpeed > ShouldMoveSpeedThreshold && (bHasMovementInput || bIsTurningInPlace);
	bIsFalling = CharacterMovement->IsFalling();
	MovementDirection = CalculateMovementDirection(
		AnimationVelocity,
		ActorRotation,
		CharacterMovement->bOrientRotationToMovement);
}

void UFightingAnimInstance::CacheOwnerReferences()
{
	OwningCharacter = Cast<ACharacter>(TryGetPawnOwner());
	CharacterMovement = IsValid(OwningCharacter) ? OwningCharacter->GetCharacterMovement() : nullptr;
	ResetLocomotionData();

	if (!IsValid(OwningCharacter) || !IsValid(CharacterMovement))
	{
		OwningCharacter = nullptr;
		CharacterMovement = nullptr;
	}
}

void UFightingAnimInstance::ResetLocomotionData()
{
	AnimationVelocity = FVector::ZeroVector;
	GroundSpeed = 0.0;
	MovementDirection = 0.0;
	bShouldMove = false;
	bIsFalling = false;
	PreviousActorYaw = 0.0;
	bHasPreviousActorYaw = false;
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingAnimInstanceBlockedVelocityTest,
	"TndaFighter.Fighting.Animation.BlockedVelocityThreshold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFightingAnimInstanceBlockedVelocityTest::RunTest(const FString& Parameters)
{
	const FVector Acceleration = FVector::YAxisVector * 2.0;

	TestTrue(
		TEXT("低於門檻時使用輸入方向與 300 cm/s"),
		SelectAnimationVelocity(FVector(299.9, 0.0, 0.0), Acceleration, 300.0, FVector::ZeroVector).Equals(FVector(0.0, 300.0, 0.0)));
	TestTrue(
		TEXT("等於門檻時仍使用輸入方向與 300 cm/s"),
		SelectAnimationVelocity(FVector(300.0, 0.0, 0.0), Acceleration, 300.0, FVector::ZeroVector).Equals(FVector(0.0, 300.0, 0.0)));
	TestTrue(
		TEXT("高於門檻時保留實際速度"),
		SelectAnimationVelocity(FVector(300.1, 0.0, 0.0), Acceleration, 300.0, FVector::ZeroVector).Equals(FVector(300.1, 0.0, 0.0)));
	TestTrue(
		TEXT("受阻判斷使用完整三維速度"),
		SelectAnimationVelocity(FVector(0.0, 0.0, 301.0), Acceleration, 300.0, FVector::ZeroVector).Equals(FVector(0.0, 0.0, 301.0)));
	TestEqual(TEXT("Ground Speed 的產品計算忽略垂直分量"), CalculateGroundSpeed(FVector(0.0, 0.0, 301.0)), 0.0);
	TestEqual(
		TEXT("orient-to-movement 會把超出範圍的方向限制在 -45 度"),
		CalculateMovementDirection(FVector(0.0, -300.0, 0.0), FRotator::ZeroRotator, true),
		-45.0);
	TestEqual(
		TEXT("strafe 模式保留 Unreal 標準方向的完整值"),
		CalculateMovementDirection(FVector(0.0, -300.0, 0.0), FRotator::ZeroRotator, false),
		-90.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingAnimInstanceTurningVelocityTest,
	"TndaFighter.Fighting.Animation.TurningVelocity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFightingAnimInstanceTurningVelocityTest::RunTest(const FString& Parameters)
{
	const FVector TurningVelocity = FVector::ForwardVector * 300.0;
	TestTrue(
		TEXT("無移動輸入的原地轉向使用步行速度"),
		SelectAnimationVelocity(FVector::ZeroVector, FVector::ZeroVector, 300.0, TurningVelocity).Equals(TurningVelocity));
	TestTrue(
		TEXT("受阻移動輸入優先於轉向補償"),
		SelectAnimationVelocity(FVector::ZeroVector, FVector::RightVector, 300.0, TurningVelocity).Equals(FVector::RightVector * 300.0));
	TestTrue(
		TEXT("正常移動輸入保留實際速度"),
		SelectAnimationVelocity(FVector::RightVector * 500.0, FVector::RightVector, 300.0, TurningVelocity).Equals(FVector::RightVector * 500.0));
	TestTrue(
		TEXT("停止轉向且沒有輸入時不殘留步行速度"),
		SelectAnimationVelocity(FVector::ZeroVector, FVector::ZeroVector, 300.0, FVector::ZeroVector).IsNearlyZero());
	TestTrue(
		TEXT("正向跨越 180 度使用最短角差"),
		FMath::IsNearlyEqual(CalculateYawSpeed(179.0, -179.0, 0.1f, true), 20.0, 0.001));
	TestTrue(
		TEXT("反向跨越 180 度使用最短角差"),
		FMath::IsNearlyEqual(CalculateYawSpeed(-179.0, 179.0, 0.1f, true), -20.0, 0.001));
	TestEqual(TEXT("出生第一筆角度不觸發轉向"), CalculateYawSpeed(0.0, 180.0, 0.1f, false), 0.0);
	TestEqual(TEXT("零時間不計算角速度"), CalculateYawSpeed(0.0, 90.0, 0.0f, true), 0.0);
	TestEqual(TEXT("停止旋轉時角速度歸零"), CalculateYawSpeed(90.0, 90.0, 0.1f, true), 0.0);
	return true;
}

#endif
