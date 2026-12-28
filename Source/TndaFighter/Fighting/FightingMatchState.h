// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FightingRoundTypes.h"
#include "FightingMatchState.generated.h"

/** GameMode 保存的先取兩勝整場資料；公開介面只傳副本，UI 不自行累積比分。 */
USTRUCT(BlueprintType)
struct FFightingMatchState
{
	GENERATED_BODY()
	/** 本次比賽身分；整場重設才遞增，不與顯示回合號混用。 */
	UPROPERTY(BlueprintReadOnly)
	int32 Match = 1;
	/** 顯示回合；正常勝利銜接才加一，Draw 及手動重打保留。 */
	UPROPERTY(BlueprintReadOnly)
	int32 DisplayRound = 1;
	/** 固定玩家目前勝場，範圍 0～2。 */
	UPROPERTY(BlueprintReadOnly)
	int32 PlayerWins = 0;
	/** 固定 CPU 目前勝場，範圍 0～2。 */
	UPROPERTY(BlueprintReadOnly)
	int32 CpuWins = 0;
	/** 第二勝定案即為 true；此後停止自動再戰及手動 Round Reset。 */
	UPROPERTY(BlueprintReadOnly)
	bool bFinished = false;
	/** 只有整場結束才有勝方，沒有整場平手。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingRoundWinner Winner = EFightingRoundWinner::None;
	/** 造成第二勝的不可變正式回合結果；未終局時無效。 */
	UPROPERTY(BlueprintReadOnly)
	FFightingRoundResult FinalRound;
	/** 展示去重只比較此資料的可見欄位與終局所屬交手。 */
	bool operator==(const FFightingMatchState& Other) const
	{
		return Match == Other.Match && DisplayRound == Other.DisplayRound && PlayerWins == Other.PlayerWins
			&& CpuWins == Other.CpuWins && bFinished == Other.bFinished && Winner == Other.Winner
			&& FinalRound.Round == Other.FinalRound.Round && FinalRound.bValid == Other.FinalRound.bValid;
	}
};
