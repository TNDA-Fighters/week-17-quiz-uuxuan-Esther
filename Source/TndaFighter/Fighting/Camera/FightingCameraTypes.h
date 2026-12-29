// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Fighting/Camera/CombatCameraShot.h"

/** 角色在一次成功攻擊期間提供給共用攝影機的主構圖請求。 */
struct FFightingCameraShotRequest
{
	ECombatCameraShot Shot = ECombatCameraShot::None;
	int32 CommandId = INDEX_NONE;
	uint32 ActivationSerial = 0;

	bool IsActive() const { return Shot != ECombatCameraShot::None && ActivationSerial != 0; }
};

/** 正常格鬥構圖的 Blueprint 可調參數快照。 */
struct FFightingCameraBaseConfig
{
	float FocusHeight = 45.0f;
	FRotator FixedRotation = FRotator(-10.0f, 0.0f, 0.0f);
	float MinCameraDistance = 440.0f;
	float MaxCameraDistance = 690.0f;
	float MinFighterDistance = 110.0f;
	float MaxFighterDistance = 570.0f;
	float DistanceInterpolationSpeed = 5.0f;
	float MaxVerticalFocusOffset = 250.0f;
	float FieldOfView = 55.0f;
};

/** CameraActor 每幀收集的世界狀態；Director 不持有 Actor 或 Component。 */
struct FFightingCameraFrameInput
{
	FVector PlayerLocation = FVector::ZeroVector;
	FVector CpuLocation = FVector::ZeroVector;
	FRotator CurrentBoomRotation = FRotator::ZeroRotator;
	FFightingCameraShotRequest PlayerShot;
	FFightingCameraShotRequest CpuShot;
	/**
	 * 任一方處於離地軌跡期間（例如越頂）時為 true：最終構圖的 Yaw 維持 CurrentBoomRotation，讓雙方在畫面上左右交換，
	 * 避免雙方連線在越過瞬間轉向造成鏡頭急甩。焦點、臂長與 FOV 照常計算；解除後由 Director 以限速追回正常構圖。
	 */
	bool bLockBoomYaw = false;
	/** 雙方的命中震動事件序號；Director 比對與上次觀察值是否不同來判斷是否有新的震動事件（hit-push-shake）。 */
	uint32 PlayerShakeSerial = 0;
	uint32 CpuShakeSerial = 0;
};

/** Director 計算完成、可直接套到 CameraActor 元件的完整構圖。 */
struct FFightingCameraPose
{
	FVector FocusLocation = FVector::ZeroVector;
	FRotator BoomRotation = FRotator::ZeroRotator;
	float TargetArmLength = 100.0f;
	float FieldOfView = 55.0f;
};
