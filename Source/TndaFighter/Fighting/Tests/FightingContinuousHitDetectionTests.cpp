// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Fighting/FightingContinuousHitDetection.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFightingContinuousHitGeometryTest,
	"TndaFighter.Fighting.Combat.ContinuousHitGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 以明確分離的座標驗證弧線接觸、長弦誤傷反例與貼身零位移，避免只測數值不穩定的相切案例。 */
bool FFightingContinuousHitGeometryTest::RunTest(const FString& Parameters)
{
	using TndaFighter::HitDetection::FindFirstSpherePathCapsuleIntersection;
	using TndaFighter::HitDetection::FindFirstMovingSphereCapsuleIntersection;
	using TndaFighter::HitDetection::ComputeSphereCapsuleContact;
	constexpr double SphereRadius = 0.25;
	constexpr double CapsuleRadius = 0.25;
	double ContactAlpha = -1.0;

	const FVector CapsulePoint = FVector::ZeroVector;
	const TArray<FVector> CurvedHitPath = {
		FVector(-2.0, -2.0, 0.0),
		FVector(0.0, 0.0, 0.0),
		FVector(2.0, -2.0, 0.0)
	};
	TestTrue(
		TEXT("弧線中段接觸且兩端分離時仍命中"),
		FindFirstSpherePathCapsuleIntersection(
			CurvedHitPath, SphereRadius, CapsulePoint, CapsulePoint, CapsuleRadius, ContactAlpha));
	TestTrue(TEXT("弧線接觸回報折線中段的最早時間"), ContactAlpha > 0.0 && ContactAlpha < 0.5);

	const TArray<FVector> CurvedMissPath = {
		FVector(-2.0, 0.0, 0.0),
		FVector(0.0, -2.0, 0.0),
		FVector(2.0, 0.0, 0.0)
	};
	TestFalse(
		TEXT("兩端長弦穿過但實際折線繞開時不得誤傷"),
		FindFirstSpherePathCapsuleIntersection(
			CurvedMissPath, SphereRadius, CapsulePoint, CapsulePoint, CapsuleRadius, ContactAlpha));

	const TArray<FVector> StationaryContact = { FVector(0.4, 0.0, 0.0) };
	TestTrue(
		TEXT("單一樣本的零位移球體與膠囊重疊時命中"),
		FindFirstSpherePathCapsuleIntersection(
			StationaryContact, SphereRadius, CapsulePoint, CapsulePoint, CapsuleRadius, ContactAlpha));
	TestEqual(TEXT("零位移接觸時間固定在單點起點"), ContactAlpha, 0.0);

	TestTrue(
		TEXT("移動對手只在幀中經過靜止球時仍接觸"),
		FindFirstMovingSphereCapsuleIntersection(
			FVector::ZeroVector, FVector::ZeroVector, SphereRadius,
			FVector(-2.0, 0.0, 0.0), FVector(-2.0, 0.0, 0.0),
			FVector(2.0, 0.0, 0.0), FVector(2.0, 0.0, 0.0), CapsuleRadius, ContactAlpha));
	TestTrue(TEXT("移動對手首次接觸在幀中而非終點"), ContactAlpha > 0.0 && ContactAlpha < 0.5);
	TestFalse(
		TEXT("球與膠囊平行移動且始終分離不得因世界掃掠交叉誤傷"),
		FindFirstMovingSphereCapsuleIntersection(
			FVector(-2.0, 0.0, 0.0), FVector(2.0, 0.0, 0.0), SphereRadius,
			FVector(-2.0, 2.0, 0.0), FVector(-2.0, 2.0, 0.0),
			FVector(2.0, 2.0, 0.0), FVector(2.0, 2.0, 0.0), CapsuleRadius, ContactAlpha));
	TestTrue(
		TEXT("膠囊轉向造成幀中接觸時仍命中"),
		FindFirstMovingSphereCapsuleIntersection(
			FVector::ZeroVector, FVector::ZeroVector, SphereRadius,
			FVector(-2.0, -2.0, 0.0), FVector(-2.0, 2.0, 0.0),
			FVector(2.0, -2.0, 0.0), FVector(2.0, 2.0, 0.0), CapsuleRadius, ContactAlpha));

	const auto Surface = ComputeSphereCapsuleContact(
		FVector(0.5, 0.0, 0.0), FVector(-1.0, 0.0, 0.0),
		FVector(0.0, 0.0, -1.0), FVector(0.0, 0.0, 1.0), 0.25);
	TestTrue(TEXT("接觸位置在受擊膠囊表面"), Surface.Location.Equals(FVector(0.25, 0.0, 0.0), 0.0001));
	TestTrue(TEXT("接觸方向由受擊方指向球心"), Surface.Normal.Equals(FVector::ForwardVector, 0.0001));
	const auto Centered = ComputeSphereCapsuleContact(
		FVector::ZeroVector, FVector(0.0, 1.0, 0.0),
		FVector::ZeroVector, FVector::ZeroVector, 0.25);
	TestTrue(TEXT("球心與膠囊軸重合時仍有穩定接觸方向"), Centered.Normal.Equals(FVector::RightVector, 0.0001));

	return true;
}

#endif
