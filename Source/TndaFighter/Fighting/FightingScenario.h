// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UWorld;

/** 教學情境的單一執行者；只由 Console 啟動，GameMode 經同一清理順序取消。 */
namespace FightingScenario
{
	/** 取消指定 World 的執行情境或等待開戰請求，先還原設定再讓 Reset 清戰鬥暫態；Shipping 無副作用。 */
	void CancelForWorld(UWorld* World, const TCHAR* Reason);
}
