// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingCommandLink.h"
#include "Animation/AnimMontage.h"
#include "FightingCommandLinkNotify.h"
#include "FightingAirborneArcNotifyState.h"
#include "FightingDamageNotifyState.h"

bool FFightingAttackTiming::ReadMontage(const UAnimMontage* Montage, FFightingAttackTiming& OutTiming, TArray<FString>& OutErrors)
{
	OutTiming = FFightingAttackTiming();
	if (!::IsValid(Montage)) { OutErrors.Add(TEXT("Field=Notify: Montage 無效。")); return false; }
	FFightingAttackTiming Timing;
	Timing.Length = Montage->GetPlayLength();
	int32 DamageCount = 0;
	int32 PreorderCount = 0;
	int32 EnableCount = 0;
	int32 DisableCount = 0;
	int32 AirborneCount = 0;
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		// GetTime 是作者保存的素材標記；TriggerTimeOffset 與排隊位置都不另作時間來源。
		if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UFightingDamageNotifyState>())
		{
			++DamageCount;
			Timing.DamageBegin = Event.GetTime();
			Timing.DamageEnd = Event.GetTime() + Event.GetDuration();
		}
		// NotifyStateClass 是資產裡的標記實例，軌跡參數就存在它身上；起招時一併快照，之後改資產不影響進行中的攻擊。
		if (const UFightingAirborneArcNotifyState* Arc = Cast<UFightingAirborneArcNotifyState>(Event.NotifyStateClass))
		{
			++AirborneCount;
			Timing.AirborneBegin = Event.GetTime();
			Timing.AirborneEnd = Event.GetTime() + Event.GetDuration();
			Timing.AirborneDistanceCm = Arc->HorizontalDistanceCm;
			Timing.AirborneApexHeightCm = Arc->ApexHeightCm;
			// GetRichCurveConst 會跟隨外部曲線資產；複製成值，資產之後改動不影響這次攻擊。
			if (const FRichCurve* Height = Arc->HeightCurve.GetRichCurveConst()) { Timing.AirborneHeightCurve = *Height; }
			if (const FRichCurve* Progress = Arc->ProgressCurve.GetRichCurveConst()) { Timing.AirborneProgressCurve = *Progress; }
		}
		if (Event.Notify && Event.Notify->IsA<UFightingCommandLinkPreorderNotify>()) { ++PreorderCount; Timing.Preorder = Event.GetTime(); }
		if (Event.Notify && Event.Notify->IsA<UFightingCommandLinkEnableNotify>()) { ++EnableCount; Timing.Enable = Event.GetTime(); }
		if (Event.Notify && Event.Notify->IsA<UFightingCommandLinkDisableNotify>()) { ++DisableCount; Timing.Disable = Event.GetTime(); }
	}
	const int32 ErrorsBefore = OutErrors.Num();
	const auto CheckCount = [&OutErrors](const TCHAR* Name, int32 Count, int32 Expected)
	{
		if (Count != Expected) { OutErrors.Add(FString::Printf(TEXT("Field=%s: 必須恰有 %d 個，實際為 %d。"), Name, Expected, Count)); }
	};
	// 1. 打不打人：沒有 Damage 標記才是無傷害招式。有傷害招式四者各一；無傷害招式的三種 Link 標記要嘛全無、
	//    要嘛各一（ADR-0009：落地後可接招），只出現一部分就報缺漏，不猜作者意圖。
	//    例外：沒有 Damage、沒有離地段卻有 Link 標記，只可能是有傷害招式漏放 Damage，依有傷害招式報「DamageNotify 缺漏」才對症。
	const int32 LinkMarkerCount = PreorderCount + EnableCount + DisableCount;
	Timing.bNoDamage = DamageCount == 0 && !(LinkMarkerCount > 0 && AirborneCount == 0);
	Timing.bHasLinkMarkers = PreorderCount == 1 && EnableCount == 1 && DisableCount == 1;
	if (!Timing.bNoDamage || LinkMarkerCount > 0)
	{
		if (!Timing.bNoDamage) { CheckCount(TEXT("DamageNotify"), DamageCount, 1); }
		CheckCount(TEXT("PreorderNotify"), PreorderCount, 1);
		CheckCount(TEXT("EnableNotify"), EnableCount, 1);
		CheckCount(TEXT("DisableNotify"), DisableCount, 1);
	}
	// 2. 有沒有離地段：與打不打人分開讀；一招只能有一段。
	Timing.bHasAirborne = AirborneCount == 1;
	if (AirborneCount > 1) { CheckCount(TEXT("AirborneNotify"), AirborneCount, 1); }
	// 3. 目前限制：無傷害招式靠落地劃分 Startup／Recovery，因此必須帶離地段；有傷害招式的離地尚未設計接招與命中時序，先拒絕。
	if (Timing.bNoDamage && AirborneCount == 0)
	{
		OutErrors.Add(TEXT("Field=AirborneNotify: 無傷害招式目前必須恰有一段 Airborne Arc（落地即 Startup／Recovery 的分界）。"));
	}
	if (!Timing.bNoDamage && AirborneCount > 0)
	{
		OutErrors.Add(TEXT("Field=AirborneNotify: 有傷害招式目前不支援 Airborne Arc；需要離地請把 Damage Notify 移除。"));
	}
	// 無傷害招式的接招只能在落地後發生：Preorder 早於起跳沒有意義（起跳前不可能越過），Enable 早於落地會在空中交接。
	if (Timing.bNoDamage && Timing.bHasLinkMarkers && Timing.bHasAirborne
		&& (Timing.Preorder < Timing.AirborneBegin - BoundaryTolerance || Timing.Enable < Timing.AirborneEnd - BoundaryTolerance))
	{
		OutErrors.Add(TEXT("Field=LinkNotify: 無傷害招式的 Preorder 不得早於 Airborne Arc 起點，Enable 不得早於 Airborne Arc 終點。"));
	}
	// 4. 軌跡形狀只在讀取時檢查一次（取樣成本不放進每幀呼叫的 IsValid）：從起跳點出發、在完整距離與起跳高度落地，
	//    水平進度不倒退，所有取樣值有限。
	if (Timing.bHasAirborne)
	{
		constexpr float EndpointTolerance = 1.0e-3f;
		constexpr int32 Samples = 60;
		const FRichCurve& Height = Timing.AirborneHeightCurve;
		const FRichCurve& Progress = Timing.AirborneProgressCurve;
		if (Height.GetNumKeys() > 0 && (!FMath::IsNearlyZero(Height.Eval(0.0f), EndpointTolerance) || !FMath::IsNearlyZero(Height.Eval(1.0f), EndpointTolerance)))
		{
			OutErrors.Add(TEXT("Field=AirborneCurve: HeightCurve 在 0 與 1 都必須為 0（從起跳高度出發、回到起跳高度）。"));
		}
		if (Progress.GetNumKeys() > 0 && (!FMath::IsNearlyZero(Progress.Eval(0.0f), EndpointTolerance) || !FMath::IsNearlyEqual(Progress.Eval(1.0f), 1.0f, EndpointTolerance)))
		{
			OutErrors.Add(TEXT("Field=AirborneCurve: ProgressCurve 必須在 0 取 0、在 1 取 1（完整走完水平距離）。"));
		}
		bool bFinite = true;
		bool bMonotonic = true;
		float Previous = Progress.GetNumKeys() > 0 ? Progress.Eval(0.0f) : 0.0f;
		for (int32 Index = 0; Index <= Samples; ++Index)
		{
			const float T = static_cast<float>(Index) / Samples;
			const FVector2D Sample = Timing.AirborneArcAt(T);
			bFinite &= FMath::IsFinite(Sample.X) && FMath::IsFinite(Sample.Y);
			const float Current = Progress.GetNumKeys() > 0 ? Progress.Eval(T) : T;
			bMonotonic &= Current >= Previous - EndpointTolerance;
			Previous = Current;
		}
		if (!bFinite) { OutErrors.Add(TEXT("Field=AirborneCurve: 曲線取樣出現非有限值。")); }
		if (!bMonotonic) { OutErrors.Add(TEXT("Field=AirborneCurve: ProgressCurve 不得倒退（水平掃掠只往前）。")); }
	}
	if (OutErrors.Num() == ErrorsBefore && !Timing.IsValid())
	{
		OutErrors.Add(Timing.bNoDamage
			? (Timing.bHasLinkMarkers
				? TEXT("Field=NotifyTiming: 時間須有限且滿足 0 <= AirborneBegin <= Preorder < Enable < Disable < MontageLength 且 AirborneEnd <= Enable，軌跡參數須有限且不小於 0。")
				: TEXT("Field=NotifyTiming: 時間須有限且滿足 0 <= AirborneBegin < AirborneEnd < MontageLength，軌跡參數須有限且不小於 0。"))
			: TEXT("Field=NotifyTiming: 時間須有限且滿足 0 <= Preorder < DamageBegin < DamageEnd < Enable < Disable < MontageLength。"));
	}
	if (OutErrors.Num() != ErrorsBefore) { return false; }
	OutTiming = Timing;
	return true;
}

bool FFightingAttackTiming::IsValid() const
{
	const bool bLinkMarkersFinite = FMath::IsFinite(Preorder) && FMath::IsFinite(Enable) && FMath::IsFinite(Disable) && FMath::IsFinite(Length);
	const bool bAttackMarkersValid = bNoDamage
		// 無傷害招式：沒有 Link 標記就沒有窗口；有標記時三者遞增，且不早於離地段的起點與終點（落地後才有 Link 階段）。
		? (!bHasLinkMarkers || (bLinkMarkersFinite && 0.0f <= Preorder && Preorder < Enable && Enable < Disable && Disable < Length
			&& Preorder >= AirborneBegin - BoundaryTolerance && Enable >= AirborneEnd - BoundaryTolerance))
		: (bLinkMarkersFinite && FMath::IsFinite(DamageBegin) && FMath::IsFinite(DamageEnd)
			&& 0.0f <= Preorder && Preorder < DamageBegin && DamageBegin < DamageEnd
			&& DamageEnd < Enable && Enable < Disable && Disable < Length);
	const bool bAirborneValid = !bHasAirborne || (FMath::IsFinite(AirborneBegin) && FMath::IsFinite(AirborneEnd) && FMath::IsFinite(Length)
		&& 0.0f <= AirborneBegin && AirborneBegin < AirborneEnd && AirborneEnd < Length
		&& FMath::IsFinite(AirborneDistanceCm) && AirborneDistanceCm >= 0.0f
		&& FMath::IsFinite(AirborneApexHeightCm) && AirborneApexHeightCm >= 0.0f);
	// 無傷害招式的階段分界來自落地，缺離地段時沒有合法的 Recovery 起點。
	return bAttackMarkersValid && bAirborneValid && (!bNoDamage || bHasAirborne);
}

FVector2D FFightingAttackTiming::AirborneArcAt(float Alpha) const
{
	const float T = FMath::Clamp(Alpha, 0.0f, 1.0f);
	const float Progress = AirborneProgressCurve.GetNumKeys() > 0 ? AirborneProgressCurve.Eval(T) : T;
	const float HeightRatio = AirborneHeightCurve.GetNumKeys() > 0 ? AirborneHeightCurve.Eval(T) : 4.0f * T * (1.0f - T);
	return FVector2D(AirborneDistanceCm * Progress, AirborneApexHeightCm * HeightRatio);
}

EFightingAttackPhase FFightingAttackTiming::PhaseAt(float Position) const
{
	const float At = Reached(Position);
	// 無傷害招式沒有 Active：落地前都算 Startup（空中被打屬破招）；帶 Link 標記時落地起為 Link、Disable 起為 Recovery，
	// 兩者被打都屬確反，所以既有的命中分類不因 Link 階段改變。
	if (bNoDamage)
	{
		if (!IsValid() || At < AirborneEnd) { return EFightingAttackPhase::Startup; }
		return bHasLinkMarkers && At < Disable ? EFightingAttackPhase::Link : EFightingAttackPhase::Recovery;
	}
	if (!IsValid() || At < DamageBegin) { return EFightingAttackPhase::Startup; }
	if (At < DamageEnd) { return EFightingAttackPhase::Active; }
	if (At < Disable) { return EFightingAttackPhase::Link; }
	return EFightingAttackPhase::Recovery;
}

bool FFightingAttackTiming::CanPreorder(float Position) const
{
	const float At = Reached(Position);
	return bHasLinkMarkers && IsValid() && At >= Preorder && At < Disable;
}

bool FFightingAttackTiming::CanLink(float Position) const
{
	const float At = Reached(Position);
	return bHasLinkMarkers && IsValid() && At >= Enable && At < Disable;
}

bool FFightingCommandBuffer::Submit(FName InAttack, const TArray<int32>& InDirections, double Now, bool bValidCandidate)
{
	if (!IsPending(Now)) { Clear(); }
	if (!bValidCandidate || InAttack.IsNone()) { return false; }
	Attack = InAttack;
	Directions = InDirections;
	SubmittedAt = Now;
	++Generation;
	return true;
}

bool FFightingCommandBuffer::IsPending(double Now) const
{
	return !Attack.IsNone() && FMath::IsFinite(Now) && Now >= SubmittedAt && Now < SubmittedAt + Lifetime;
}

double FFightingCommandBuffer::Remaining(double Now) const
{
	return IsPending(Now) ? SubmittedAt + Lifetime - Now : 0.0;
}

void FFightingCommandBuffer::Clear()
{
	Attack = NAME_None;
	Directions.Reset();
	SubmittedAt = 0.0;
	++Generation;
}

void FFightingCommandBuffer::Expire(uint64 ExpectedGeneration, double Now)
{
	if (Generation == ExpectedGeneration && !IsPending(Now)) { Clear(); }
}
