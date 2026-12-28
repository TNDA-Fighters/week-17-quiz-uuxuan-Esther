// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Fighting/Camera/FightingCameraTypes.h"

/** Shot adapter 每幀取得的即時雙方狀態與正常構圖。 */
struct FFightingCameraShotContext
{
	const FFightingCameraBaseConfig& BaseConfig;
	const FFightingCameraFrameInput& Frame;
	const FFightingCameraPose& NormalPose;
	float InitialFocusZ = 0.0f;
	float FighterDistance = 0.0f;
};

/** 純 C++ 主構圖擴充點；實作不暴露給 Blueprint。 */
class IFightingCameraShot
{
public:
	virtual ~IFightingCameraShot() = default;
	virtual int32 GetPriority() const = 0;
	virtual float GetBlendInDuration() const = 0;
	virtual float GetBlendOutDuration() const = 0;
	virtual FFightingCameraPose Evaluate(const FFightingCameraShotContext& Context) const = 0;
};
