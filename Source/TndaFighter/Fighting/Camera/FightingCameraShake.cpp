// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "Fighting/Camera/FightingCameraShake.h"

void FFightingCameraShake::Init()
{
	// 新事件一律取代舊震動：先清掉尚未結束的進度，再從 0 秒開始。
	End();
	bActive = true;
	Elapsed = 0.0f;
}

void FFightingCameraShake::Tick(float DeltaSeconds)
{
	if (!bActive)
	{
		return;
	}
	// 負的 DeltaSeconds 視為 0；暫停時 DeltaSeconds 為 0，時間不推進、畫面停在目前的偏移。
	// 累加後限制不超過 Duration，避免最後一幀超出公式定義範圍。
	Elapsed = FMath::Min(Elapsed + FMath::Max(0.0f, DeltaSeconds), Duration);
	// 停止條件：累計到總時長就結束，下一次合成即回到原構圖。
	if (Elapsed >= Duration)
	{
		End();
	}
}

void FFightingCameraShake::End()
{
	// 只清除震動狀態；不保存或還原相機位置，因為 Director 每幀都從原構圖重新計算。
	bActive = false;
	Elapsed = 0.0f;
}

FVector FFightingCameraShake::GetLocalOffset() const
{
	if (!bActive)
	{
		return FVector::ZeroVector;
	}
	// 震動公式：Offset = A × (1 − t/T) × Sin(2π f t)
	//   T = 0.15 秒總時長、t = 已經過時間（限制在 [0, T]）、A = 4 cm 振幅、f = 20 Hz 頻率。
	//   Sin 讓鏡頭左右來回擺動；(1 − t/T) 讓振幅從 A 線性衰減到 0，結束時自然回到原位。
	const float T = Duration;
	const float t = FMath::Clamp(Elapsed, 0.0f, T);
	const float Fade = 1.0f - t / T;
	const float Offset = Amplitude * Fade * FMath::Sin(2.0f * PI * Frequency * t);
	// 相機本地座標：X 前、Y 右、Z 上；只沿右方向擺動，由 Director 轉成世界方向。
	return FVector(0.0f, Offset, 0.0f);
}
