// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Fighting/Camera/FightingCameraTypes.h"

class IFightingCameraShot;
#if WITH_DEV_AUTOMATION_TESTS
struct FFightingCameraDirectorTestAccess;
#endif

/**
 * 純 C++ 格鬥鏡頭決策模組。呼叫端只提供 frame input 並套用 pose；效果仲裁、轉場與混合均封裝於此。
 */
class TNDAFIGHTER_API FFightingCameraDirector
{
public:
	FFightingCameraDirector();
	~FFightingCameraDirector();

	FFightingCameraPose Initialize(const FFightingCameraBaseConfig& BaseConfig, const FFightingCameraFrameInput& InitialFrame);
	TOptional<FFightingCameraPose> Update(const FFightingCameraFrameInput& FrameInput, float DeltaSeconds);
private:
#if WITH_DEV_AUTOMATION_TESTS
	friend struct FFightingCameraDirectorTestAccess;
	void RegisterTestShot(ECombatCameraShot Shot, TUniquePtr<IFightingCameraShot> Adapter);
	bool IsShotRegistered(ECombatCameraShot Shot) const;
#endif

	class FImpl;
	TUniquePtr<FImpl> Impl;
};
