// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "TndaMatchTypes.generated.h"

/**
 * 挑戰關卡種類；None 代表一般規則。由主選單的對戰請求帶著跨圖，stage1 的戰鬥 GameMode 讀取後套用。
 * 列舉順序與主選單挑戰頁的展示順序一致；新增額外挑戰時加在最後，不重排既有值。
 */
UENUM(BlueprintType)
enum class ETndaChallengeMode : uint8
{
	/** 一般規則（單人或雙人對戰）。 */
	None,
	/** 挑戰 1：倒數加倍、半血開局。 */
	FastTimerHalfHp,
	/** 挑戰 2：把鐵壁逼出場。 */
	IronWall,
	/** 挑戰 3：限時血量戰。 */
	TimedHpBattle
};

/**
 * 一次「從主選單開始對戰」的完整選擇。只由 GameFlow 保管、由戰鬥 GameMode 在 InitGame 讀取一次；
 * 預設值就是單人一般對戰，所以取消、失敗或直接開 stage1 時回到預設即不會殘留上一場的特殊規則。
 */
USTRUCT(BlueprintType)
struct FTndaMatchRequest
{
	GENERATED_BODY()

	/** true：雙人對戰，2P 操作原本的 CPU 角色；false：1P 對 CPU。 */
	UPROPERTY(BlueprintReadOnly, Category="Match")
	bool bVersus = false;

	/** 挑戰種類；一般對戰為 None。 */
	UPROPERTY(BlueprintReadOnly, Category="Match")
	ETndaChallengeMode Challenge = ETndaChallengeMode::None;
};

/** Log 用的固定英文名稱，方便在 Output Log 搜尋；不受本地化影響。 */
inline const TCHAR* LexToString(ETndaChallengeMode Mode)
{
	switch (Mode)
	{
	case ETndaChallengeMode::FastTimerHalfHp: return TEXT("FastTimerHalfHp");
	case ETndaChallengeMode::IronWall: return TEXT("IronWall");
	case ETndaChallengeMode::TimedHpBattle: return TEXT("TimedHpBattle");
	default: return TEXT("None");
	}
}
