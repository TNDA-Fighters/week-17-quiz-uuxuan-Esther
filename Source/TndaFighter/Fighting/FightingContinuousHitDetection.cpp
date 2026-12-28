// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingContinuousHitDetection.h"

namespace
{
	/** 二分只用來定位已證明存在的首次接觸；24 次在目前最長 1／120 秒移動段上已遠小於碰撞形狀誤差。 */
	constexpr int32 ContinuousHitContactBisectionIterations = 24;

	/**
	 * 找出單一球心線段最早進入膠囊膨脹半徑的比例。點到線段的平方距離是凸函式，
	 * 因此從起點到全域最近點只會趨近接觸，可在該區間安全二分第一個進入點。
	 */
	bool FindFirstSphereSegmentCapsuleIntersection(
		const FVector& SphereStart,
		const FVector& SphereEnd,
		double ContactDistanceSquared,
		const FVector& CapsuleStart,
		const FVector& CapsuleEnd,
		double& OutSegmentAlpha)
	{
		if (FMath::PointDistToSegmentSquared(SphereStart, CapsuleStart, CapsuleEnd) <= ContactDistanceSquared)
		{
			OutSegmentAlpha = 0.0;
			return true;
		}

		const FVector SphereMovement = SphereEnd - SphereStart;
		const double MovementLengthSquared = SphereMovement.SizeSquared();
		if (MovementLengthSquared <= UE_DOUBLE_SMALL_NUMBER)
		{
			return false;
		}

		FVector ClosestOnSpherePath;
		FVector ClosestOnCapsule;
		FMath::SegmentDistToSegmentSafe(
			SphereStart,
			SphereEnd,
			CapsuleStart,
			CapsuleEnd,
			ClosestOnSpherePath,
			ClosestOnCapsule);
		if (FVector::DistSquared(ClosestOnSpherePath, ClosestOnCapsule) > ContactDistanceSquared)
		{
			return false;
		}

		double OutsideAlpha = 0.0;
		double InsideAlpha = FMath::Clamp(
			FVector::DotProduct(ClosestOnSpherePath - SphereStart, SphereMovement) / MovementLengthSquared,
			0.0,
			1.0);
		for (int32 Iteration = 0; Iteration < ContinuousHitContactBisectionIterations; ++Iteration)
		{
			const double CandidateAlpha = (OutsideAlpha + InsideAlpha) * 0.5;
			const FVector CandidateCenter = FMath::Lerp(SphereStart, SphereEnd, CandidateAlpha);
			if (FMath::PointDistToSegmentSquared(CandidateCenter, CapsuleStart, CapsuleEnd) <= ContactDistanceSquared)
			{
				InsideAlpha = CandidateAlpha;
			}
			else
			{
				OutsideAlpha = CandidateAlpha;
			}
		}
		OutSegmentAlpha = InsideAlpha;
		return true;
	}
}

TndaFighter::HitDetection::FSphereCapsuleContact TndaFighter::HitDetection::ComputeSphereCapsuleContact(
	const FVector& SphereCenter, const FVector& SphereMovement,
	const FVector& CapsuleStart, const FVector& CapsuleEnd, double CapsuleRadius)
{
	const FVector AxisPoint = FMath::ClosestPointOnSegment(SphereCenter, CapsuleStart, CapsuleEnd);
	// 已重疊的起點可能讓球心恰好落在膠囊軸上；用當段揮擊方向提供穩定朝向。
	FVector Normal = (SphereCenter - AxisPoint).GetSafeNormal();
	if (Normal.IsNearlyZero()) { Normal = SphereMovement.GetSafeNormal(); }
	if (Normal.IsNearlyZero()) { Normal = FVector::ForwardVector; }
	return { AxisPoint + Normal * FMath::Max(0.0, CapsuleRadius), Normal };
}

bool TndaFighter::HitDetection::FindFirstSpherePathCapsuleIntersection(
	TConstArrayView<FVector> SphereCenters,
	double SphereRadius,
	const FVector& CapsuleStart,
	const FVector& CapsuleEnd,
	double CapsuleRadius,
	double& OutPathAlpha)
{
	if (SphereCenters.IsEmpty())
	{
		return false;
	}

	// 球體沿一段中心線移動與膠囊相交，等價於兩條中心線距離不超過半徑和；半徑夾到零以抵抗異常舊資料。
	const double ContactDistance = FMath::Max(0.0, SphereRadius) + FMath::Max(0.0, CapsuleRadius);
	const double ContactDistanceSquared = FMath::Square(ContactDistance);
	const int32 SegmentCount = FMath::Max(1, SphereCenters.Num() - 1);
	for (int32 SegmentIndex = 0; SegmentIndex < SegmentCount; ++SegmentIndex)
	{
		const FVector& Start = SphereCenters[SegmentIndex];
		const FVector& End = SphereCenters[FMath::Min(SegmentIndex + 1, SphereCenters.Num() - 1)];
		double SegmentAlpha = 0.0;
		if (FindFirstSphereSegmentCapsuleIntersection(
			Start,
			End,
			ContactDistanceSquared,
			CapsuleStart,
			CapsuleEnd,
			SegmentAlpha))
		{
			OutPathAlpha = SphereCenters.Num() == 1
				? 0.0
				: (static_cast<double>(SegmentIndex) + SegmentAlpha) / static_cast<double>(SphereCenters.Num() - 1);
			return true;
		}
	}
	return false;
}

bool TndaFighter::HitDetection::FindFirstMovingSphereCapsuleIntersection(
	const FVector& SphereStart,
	const FVector& SphereEnd,
	double SphereRadius,
	const FVector& CapsuleStart0,
	const FVector& CapsuleEnd0,
	const FVector& CapsuleStart1,
	const FVector& CapsuleEnd1,
	double CapsuleRadius,
	double& OutSegmentAlpha)
{
	const double ContactDistanceSquared = FMath::Square(FMath::Max(0.0, SphereRadius) + FMath::Max(0.0, CapsuleRadius));
	const auto DistanceSquaredAt = [&](double Alpha)
	{
		return FMath::PointDistToSegmentSquared(
			FMath::Lerp(SphereStart, SphereEnd, Alpha),
			FMath::Lerp(CapsuleStart0, CapsuleStart1, Alpha),
			FMath::Lerp(CapsuleEnd0, CapsuleEnd1, Alpha));
	};
	if (DistanceSquaredAt(0.0) <= ContactDistanceSquared)
	{
		OutSegmentAlpha = 0.0;
		return true;
	}

	// 單段最多 1／120 動畫秒；把線性移動及小角度膠囊轉向切成四段，
	// 在每段找最小距離，再定位首次進入點。固定迭代數避免長幀造成無界計算。
	constexpr int32 SubdivisionCount = 4;
	constexpr int32 MinimumSearchIterations = 16;
	constexpr double GoldenFraction = 0.38196601125010515;
	for (int32 Subdivision = 0; Subdivision < SubdivisionCount; ++Subdivision)
	{
		const double StartAlpha = static_cast<double>(Subdivision) / SubdivisionCount;
		const double EndAlpha = static_cast<double>(Subdivision + 1) / SubdivisionCount;
		double Left = StartAlpha;
		double Right = EndAlpha;
		double FirstProbe = Left + (Right - Left) * GoldenFraction;
		double SecondProbe = Right - (Right - Left) * GoldenFraction;
		double FirstDistance = DistanceSquaredAt(FirstProbe);
		double SecondDistance = DistanceSquaredAt(SecondProbe);
		for (int32 Iteration = 0; Iteration < MinimumSearchIterations; ++Iteration)
		{
			if (FirstDistance <= SecondDistance)
			{
				Right = SecondProbe;
				SecondProbe = FirstProbe;
				SecondDistance = FirstDistance;
				FirstProbe = Left + (Right - Left) * GoldenFraction;
				FirstDistance = DistanceSquaredAt(FirstProbe);
			}
			else
			{
				Left = FirstProbe;
				FirstProbe = SecondProbe;
				FirstDistance = SecondDistance;
				SecondProbe = Right - (Right - Left) * GoldenFraction;
				SecondDistance = DistanceSquaredAt(SecondProbe);
			}
		}
		double InsideAlpha = (Left + Right) * 0.5;
		if (DistanceSquaredAt(InsideAlpha) > ContactDistanceSquared)
		{
			InsideAlpha = EndAlpha;
			if (DistanceSquaredAt(InsideAlpha) > ContactDistanceSquared)
			{
				continue;
			}
		}
		double OutsideAlpha = StartAlpha;
		for (int32 Iteration = 0; Iteration < ContinuousHitContactBisectionIterations; ++Iteration)
		{
			const double CandidateAlpha = (OutsideAlpha + InsideAlpha) * 0.5;
			if (DistanceSquaredAt(CandidateAlpha) <= ContactDistanceSquared)
			{
				InsideAlpha = CandidateAlpha;
			}
			else
			{
				OutsideAlpha = CandidateAlpha;
			}
		}
		OutSegmentAlpha = InsideAlpha;
		return true;
	}
	return false;
}
