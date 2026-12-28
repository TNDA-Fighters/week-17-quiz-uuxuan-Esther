// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Curves/CurveFloat.h"
#include "FightingAirborneArcNotifyState.generated.h"

/**
 * 攻擊 Montage 的離地軌跡標記，Montage Editor 顯示名稱為 `Airborne Arc`。
 *
 * 開始即起跳、結束即落地；這段期間角色位移由程式沿固定拋物線接管（ADR-0006、ADR-0008），
 * 起跳與落地的秒數只由這段標記決定，CSV 不另存幀數。軌跡的水平距離與頂點高度也放在標記上，
 * 讓不同招式在 Montage Editor 各自調整，不需要改 C++。
 *
 * 它只描述「有沒有離地、怎麼離地」，與「打不打人」無關；目前的限制（只有無傷害招式能帶這段標記）
 * 由 `FFightingAttackTiming::ReadMontage` 明確檢查，而不是由標記本身推斷。
 * 本類別沒有 Begin／End 回呼：執行期由角色依素材位置推進，避免 Notify 觸發偏移影響軌跡。
 *
 * 舊名 `UFightingCrossOverAirborneNotifyState`；唯一使用者 AM_CrossOver 已用新類別重存，轉址已移除（ADR-0008 補充）。
 */
UCLASS(meta=(DisplayName="Airborne Arc"))
class TNDAFIGHTER_API UFightingAirborneArcNotifyState : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	/** Montage Editor 軌道上顯示的名稱固定為 Airborne Arc，讓作者一眼辨認離地時段。 */
	virtual FString GetNotifyName_Implementation() const override;

	/**
	 * 整段離地沿起跳當下面向前進的水平距離（公分）。起跳時與對手中心距離小於此值就會越過對手中心。
	 * 在 Montage Editor 選取這段 Notify 後調整；只影響之後開始的攻擊，進行中的攻擊沿用起招時的快照。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Airborne Arc", meta = (ClampMin = "0", Units = "cm"))
	float HorizontalDistanceCm = 200.0f;

	/**
	 * 拋物線頂點相對起跳位置的高度（公分），在離地時段的中點到達。場地邊界依實際高度碰撞（ADR-0007），
	 * 所以這個值同時決定能不能越過矮牆；0 表示只做水平移動。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Airborne Arc", meta = (ClampMin = "0", Units = "cm"))
	float ApexHeightCm = 110.0f;

	/**
	 * 高度形狀：橫軸是離地時段的進度（0 起跳～1 落地），縱軸是相對 ApexHeightCm 的比例。
	 * 留空（沒有任何 Key）時為對稱拋物線 4t(1−t)；填了就必須在 0 與 1 取值 0（從起跳高度出發、回到起跳高度）。
	 * 用來做「快升、頂點滯空、快落」這類有力量感的節奏；在 Montage Editor 選取這段 Notify 後於 Details 直接編輯。
	 */
	UPROPERTY(EditAnywhere, Category = "Airborne Arc")
	FRuntimeFloatCurve HeightCurve;

	/**
	 * 水平進度形狀：橫軸同上，縱軸是已走完 HorizontalDistanceCm 的比例。
	 * 留空時為等速；填了就必須從 0 到 1 且不倒退（水平掃掠只往前），例如起跳最快、落地前減速。
	 */
	UPROPERTY(EditAnywhere, Category = "Airborne Arc")
	FRuntimeFloatCurve ProgressCurve;
};
