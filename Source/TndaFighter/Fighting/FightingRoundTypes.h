// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FightingCharacter.h"
#include "FightingRoundTypes.generated.h"

/** GameMode 唯一回合階段；只有 Fight 允許新增戰鬥行動，角色戰鬥狀態仍獨立管理。 */
UENUM(BlueprintType)
enum class EFightingRoundState : uint8
{
	/** 等待有效配對、控制、相機及雙方站穩擂台；允許重力。 */
	Preparing,
	/** 已就緒，依 ROUND／READY 各 2 遊戲秒等待開戰；不保存被拒絕的攻擊。 */
	Ready,
	/** 開放雙方正式戰鬥入口。 */
	Fight,
	/** 結果已定案，保留本招及終態動畫收尾。 */
	RoundOver
};

/** 結果使用角色身分，與畫面左右或結算回呼的執行者無關。 */
UENUM(BlueprintType)
enum class EFightingRoundWinner : uint8
{
	/** 尚無結果或平手，沒有勝方。 */
	None,
	/** 本機玩家獲勝。 */
	Player,
	/** CPU 獲勝。 */
	Cpu
};

/** 幀末先判雙方 KO／RingOut，再於正式到期時比較目前 HP 整數值；呈現端不可倒推。 */
UENUM(BlueprintType)
enum class EFightingRoundReason : uint8
{
	/** 尚未結束。 */
	None,
	/** 一方生命值歸零。 */
	KO,
	/** 一方出界。 */
	RingOut,
	/** 同幀雙方歸零。 */
	DoubleKO,
	/** 同幀雙方出界。 */
	DoubleRingOut,
	/** 同幀一方歸零、另一方出界。 */
	MixedKnockout,
	/** 雙方未因歸零或出界落敗，正式戰鬥時間到期。 */
	TimeOver
};

/** 正式戰鬥倒數副本；未開始、重設待處理或失效時 bValid=false，剩餘時間不可使用。 */
USTRUCT(BlueprintType)
struct FFightingRoundTimer
{
	GENERATED_BODY()
	/** 身分永遠指向目前回合，包含不可用快照。 */
	UPROPERTY(BlueprintReadOnly)
	int32 Round = 0;
	/** 時間事件的階段快照；RoundOver 表示凍結，不能僅由剩餘 0 推導結算。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingRoundState State = EFightingRoundState::Preparing;
	/** Reset 已受理而尚未清理；此時有效性一定為 false。 */
	UPROPERTY(BlueprintReadOnly)
	bool bResetPending = false;
	/** 只有 Fight 或已結算而未待重設的 RoundOver 才有有效值。 */
	UPROPERTY(BlueprintReadOnly)
	bool bValid = false;
	/** World 遊戲秒；有效時非負，RoundOver 固定為定案值。 */
	UPROPERTY(BlueprintReadOnly)
	double RemainingSeconds = 0.0;
};

/** 成對幀末定案後不再改寫的結果值；Getter 與事件皆傳副本，不提供寫入入口。 */
USTRUCT(BlueprintType)
struct FFightingRoundResult
{
	GENERATED_BODY()
	/** 是否已有正式結果；沒有結果時其他欄位不可用來判勝負。 */
	UPROPERTY(BlueprintReadOnly)
	bool bValid = false;
	/** 結果所屬回合，由 1 開始。 */
	UPROPERTY(BlueprintReadOnly)
	int32 Round = 0;
	/** 身分勝方；Draw 為 None。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingRoundWinner Winner = EFightingRoundWinner::None;
	/** 同幀雙方落敗，或無落敗且到期時同血量，均為平手。 */
	UPROPERTY(BlueprintReadOnly)
	bool bDraw = false;
	/** 唯一整體原因。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingRoundReason Reason = EFightingRoundReason::None;
	/** 定案當幀 1P 生命值，出界不自行扣血。 */
	UPROPERTY(BlueprintReadOnly)
	int32 PlayerHealth = 0;
	/** 定案當幀 CPU 生命值。 */
	UPROPERTY(BlueprintReadOnly)
	int32 CpuHealth = 0;
	/** 1P 落敗成因；命中先於出界，同角色雙成因保留 Depleted。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingKnockOutCause PlayerCause = EFightingKnockOutCause::None;
	/** CPU 落敗成因。 */
	UPROPERTY(BlueprintReadOnly)
	EFightingKnockOutCause CpuCause = EFightingKnockOutCause::None;
	/** 定案當幀的非負剩餘遊戲秒；所有結束原因皆保存，後續 Reset 不改事件副本。 */
	UPROPERTY(BlueprintReadOnly)
	double RemainingSeconds = 0.0;
};
