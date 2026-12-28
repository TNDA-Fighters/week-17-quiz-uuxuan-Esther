// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FightingCharacter.h"

/**
 * Frame Bar 單一格（一個設計幀）的顯示類別；只供 Combat Debug 繪製，不參與任何戰鬥判定。
 * Link 與 Recovery 都以黃色呈現（The Three Phases 的「後搖」），接招窗口另以 LinkWindow 加標記。
 */
enum class EFightingFrameBarCell : uint8
{
	/** 該角色在這一幀可行動（待機／防禦）或已不在攻防中。 */
	Idle,
	/** 發生幀：只有 Hurtbox，沒有 Hitbox。 */
	Startup,
	/** 判定幀：Hitbox 啟用。 */
	Active,
	/** 後搖：Link（接招窗口外）與 Recovery。 */
	Recovery,
	/** 後搖中可接招的窗口（Enable～Disable）；顏色同 Recovery 並加標記。 */
	LinkWindow,
	/** 受擊硬直。 */
	Hitstun,
	/** 防禦硬直。 */
	Blockstun
};

namespace FightingFrameBar
{
	/** 一條 Frame Bar 最多記錄的設計幀；超過後停止追加，避免異常長序列無限成長（4 秒已遠超正式連段長度）。 */
	constexpr int32 MaxFrames = 240;

	/** 依角色該幀的戰鬥狀態、攻擊階段與接招窗口決定格子類別；終態與其他狀態視為 Idle。 */
	TNDAFIGHTER_API EFightingFrameBarCell ClassifyCell(ECombatState State, EFightingAttackPhase Phase, bool bLinkWindowOpen);

	/** 格子底色：Startup 綠、Active 紅、Recovery／LinkWindow 黃、Hitstun 深紫、Blockstun 淺紫、Idle 半透明灰。 */
	TNDAFIGHTER_API FLinearColor CellColor(EFightingFrameBarCell Cell);

	/** 是否在格子上加接招窗口標記。 */
	TNDAFIGHTER_API bool HasLinkMarker(EFightingFrameBarCell Cell);

	/** 總寬度固定時的格寬：格數少時不超過 MaxCellWidth，格數多時縮窄讓整個序列放得下；0 格回傳 MaxCellWidth。 */
	TNDAFIGHTER_API float CellWidth(int32 TotalFrames, float BarWidth, float MaxCellWidth);
}

/**
 * 1P 與對手共用時間軸的 Frame Bar 紀錄器。任一方離開可行動狀態時開始新序列並清掉上一段，
 * 序列起點取第一次取樣的上一個 World Tick 時間（起手當幀），第一次取樣因此至少填入兩格；
 * 雙方都回到可行動後停止記錄但保留結果，直到下一個序列開始。格子以遊戲時間換算設計幀，
 * 一次取樣跨越多幀（低幀率或長幀）時以同一類別補滿，因此格數等於經過的設計幀數。
 */
struct TNDAFIGHTER_API FFightingFrameBarRecorder
{
	/**
	 * 取樣一次；PlayerCell 為 1P、OpponentCell 為對手，bBothActionable 表示雙方此刻都可行動。
	 * PreviousWorldTime 為上一個 World Tick 的時間：開始新序列時作為起點，讓 30 FPS 等長幀也能把起手當幀算進去。
	 */
	void Sample(double WorldTime, double PreviousWorldTime, EFightingFrameBarCell PlayerCell, EFightingFrameBarCell OpponentCell, bool bBothActionable);

	/** 清空所有紀錄，例如 PIE 結束或對手失效。 */
	void Reset();

	/** 指定角色的格子序列（0＝1P、1＝對手）。 */
	const TArray<EFightingFrameBarCell>& GetTrack(int32 Index) const { return Tracks[FMath::Clamp(Index, 0, 1)]; }

	/** 目前序列的格數。 */
	int32 NumFrames() const { return Tracks[0].Num(); }

	/** 是否正在記錄（序列尚未結束）。 */
	bool IsRecording() const { return bRecording; }

	/** 目前（或最近一次）序列開始的 World 遊戲時間；沒有序列時為 -1。 */
	double GetSequenceStartTime() const { return StartTime; }

private:
	TArray<EFightingFrameBarCell> Tracks[2];
	double StartTime = -1.0;
	bool bRecording = false;
};
