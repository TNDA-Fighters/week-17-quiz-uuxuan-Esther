// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace TndaFighter::HitDetection
{
	/** 判定膠囊表面的接觸位置，以及由受擊方指向攻擊球心的方向。 */
	struct FSphereCapsuleContact
	{
		FVector Location = FVector::ZeroVector;
		FVector Normal = FVector::ForwardVector;
	};

	TNDAFIGHTER_API FSphereCapsuleContact ComputeSphereCapsuleContact(
		const FVector& SphereCenter, const FVector& SphereMovement,
		const FVector& CapsuleStart, const FVector& CapsuleEnd, double CapsuleRadius);

	/**
	 * 找出依時間排序的球心折線最早接觸指定膠囊的位置；相鄰球心形成一段球體 sweep，單一球心則視為零位移。
	 * 膠囊以世界座標中心線端點表示，呼叫端負責從實際元件姿態與縮放建立端點及半徑。
	 * 成功時 OutPathAlpha 為整條折線的正規化進度：第一個球心是 0、最後一個是 1，單一球心固定為 0。
	 */
	TNDAFIGHTER_API bool FindFirstSpherePathCapsuleIntersection(
		TConstArrayView<FVector> SphereCenters,
		double SphereRadius,
		const FVector& CapsuleStart,
		const FVector& CapsuleEnd,
		double CapsuleRadius,
		double& OutPathAlpha);

	/** 球與膠囊兩端都依相同時間比例移動；回傳第一個真實接觸比例，不把整段世界掃掠誤作同時接觸。 */
	TNDAFIGHTER_API bool FindFirstMovingSphereCapsuleIntersection(
		const FVector& SphereStart,
		const FVector& SphereEnd,
		double SphereRadius,
		const FVector& CapsuleStart0,
		const FVector& CapsuleEnd0,
		const FVector& CapsuleStart1,
		const FVector& CapsuleEnd1,
		double CapsuleRadius,
		double& OutSegmentAlpha);
}
