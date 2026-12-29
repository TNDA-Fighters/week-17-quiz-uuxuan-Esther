// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * 命中震動的獨立狀態與公式；由 FFightingCameraDirector 持有並在每次 Update 驅動。
 * 只計算相機本地座標的偏移，不知道角色、Actor 或元件，也不保存或還原任何相機位置。
 */
class TNDAFIGHTER_API FFightingCameraShake
{
public:
	/** 開始一次新的震動；先結束舊效果，因此新的命中會從頭重新震動 Duration 秒。 */
	void Init();

	/** 推進震動時間；未啟用時不做事，負值視為 0，到達 Duration 時自動結束。 */
	void Tick(float DeltaSeconds);

	/** 停用震動並把時間歸零；之後 GetLocalOffset() 回傳零向量。 */
	void End();

	/** 只讀取目前狀態算出相機本地偏移（cm），不推進時間；未啟用時回傳零向量。 */
	FVector GetLocalOffset() const;

private:
	/** 震動總時長（秒）。 */
	static constexpr float Duration = 0.15f;
	/** 初始振幅（cm）；Week 08 為 2 cm，第十七週測驗依使用者決定加大為 4 cm。 */
	static constexpr float Amplitude = 4.0f;
	/** 擺動頻率（Hz）。 */
	static constexpr float Frequency = 20.0f;

	/** 是否正在震動。 */
	bool bActive = false;
	/** 本次震動已經過的秒數，範圍 [0, Duration]。 */
	float Elapsed = 0.0f;
};
