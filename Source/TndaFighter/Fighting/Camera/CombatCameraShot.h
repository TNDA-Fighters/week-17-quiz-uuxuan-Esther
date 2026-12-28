// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "CombatCameraShot.generated.h"

/** Command 可要求的主鏡頭構圖；數值會序列化進 DataTable，不得重編號或重複使用。 */
UENUM(BlueprintType)
enum class ECombatCameraShot : uint8
{
	None = 0 UMETA(DisplayName = "None"),
	UpperBodyCloseUp = 1 UMETA(DisplayName = "上半身特寫"),
};
