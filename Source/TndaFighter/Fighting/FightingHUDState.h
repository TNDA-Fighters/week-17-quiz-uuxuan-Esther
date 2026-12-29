// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FightingRoundTypes.h"
#include "FightingMatchState.h"
#include "FightingHUDState.generated.h"

/** GameMode 依遊戲時間選擇目前提示；展示端不排延遲回呼。 */
UENUM(BlueprintType)
enum class EFightingHUDPrompt : uint8
{
	/** 未站穩、開場已結束或已結算時，不呈現開場文字。 */
	None,
	/** 合法站穩後前兩個遊戲秒，搭配目前顯示回合。 */
	Round,
	/** 開戰前後兩個遊戲秒。 */
	Ready,
	/** 已開放操作的最初半秒。 */
	Fight,
	/** 中間回合玩家勝利，等待自動銜接。 */
	PlayerWins,
	/** 中間回合 CPU 勝利，等待自動銜接。 */
	CpuWins,
	/** 平手重打相同顯示號，不增加勝場。 */
	Draw,
	/** 本機玩家整場第二勝，保持到正式再戰。 */
	YouWin,
	/** CPU 整場第二勝，保持到正式再戰。 */
	YouLose
};

/** 正式展示快照；生命週期與百分秒共同發布，無效值不能當成時間到期。 */
USTRUCT(BlueprintType)
struct FFightingHUDState
{
	GENERATED_BODY()
	/** 內部交手身分；Reset 後即使文字相同仍通知。 */
	UPROPERTY(BlueprintReadOnly)
	int32 Round = 0;
	/** 與時間同批發布的正式比分及整場身分。 */
	UPROPERTY(BlueprintReadOnly)
	FFightingMatchState MatchState;
	/** 正式階段；展示數字為零不會修改此階段。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingRoundState State = EFightingRoundState::Preparing;
	/** 已受理的 Reset 使本快照不可用。 */
	UPROPERTY(BlueprintReadOnly)
	bool bResetPending = false;
	/** 準備為有效設定時長，戰鬥為剩餘時間，結果為凍結時間。 */
	UPROPERTY(BlueprintReadOnly)
	bool bValid = false;
	/** 向上取整的百分秒；只供展示，不回寫 Gameplay。 */
	UPROPERTY(BlueprintReadOnly)
	int32 Centiseconds = 0;
	/** 當前仍有效的提示；Reset 與結果會清除開場提示。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingHUDPrompt Prompt = EFightingHUDPrompt::None;
	/** 挑戰 3「限時血量戰」才顯示雙方累計傷害。 */
	UPROPERTY(BlueprintReadOnly)
	bool bShowDamageScore = false;
	/** 本回合 1P 打中對方的累計傷害。 */
	UPROPERTY(BlueprintReadOnly)
	int32 PlayerDamageScore = 0;
	/** 本回合 CPU（雙人模式為 2P）打中對方的累計傷害。 */
	UPROPERTY(BlueprintReadOnly)
	int32 CpuDamageScore = 0;
	/** 非負有限秒數向上取整；極大設定飽和到 int32 上限，避免溢位。 */
	static int32 ToCentiseconds(double Seconds)
	{
		return FMath::IsFinite(Seconds) && Seconds > 0.0
			? static_cast<int32>(FMath::Min(static_cast<double>(MAX_int32), FMath::CeilToDouble(Seconds * 100.0))) : 0;
	}
	/** 比較完整可見值及生命週期，避免逐幀發布相同資料。 */
	bool operator==(const FFightingHUDState& Other) const
	{
		return Round == Other.Round && State == Other.State && bResetPending == Other.bResetPending
			&& bValid == Other.bValid && Centiseconds == Other.Centiseconds && Prompt == Other.Prompt
			&& MatchState == Other.MatchState && bShowDamageScore == Other.bShowDamageScore
			&& PlayerDamageScore == Other.PlayerDamageScore && CpuDamageScore == Other.CpuDamageScore;
	}
};
