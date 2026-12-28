// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingFrameBar.h"

namespace
{
	// 名稱加 FrameBar 前綴：unity build 會與 FightingCharacter.cpp 匿名命名空間的同名 float 常數合併而衝突。
	constexpr double FrameBarDesignFramesPerSecond = 60.0;
}

EFightingFrameBarCell FightingFrameBar::ClassifyCell(ECombatState State, EFightingAttackPhase Phase, bool bLinkWindowOpen)
{
	switch (State)
	{
	case ECombatState::Attacking:
		switch (Phase)
		{
		case EFightingAttackPhase::Startup: return EFightingFrameBarCell::Startup;
		case EFightingAttackPhase::Active: return EFightingFrameBarCell::Active;
		case EFightingAttackPhase::Link: return bLinkWindowOpen ? EFightingFrameBarCell::LinkWindow : EFightingFrameBarCell::Recovery;
		case EFightingAttackPhase::Recovery: return EFightingFrameBarCell::Recovery;
		default: return EFightingFrameBarCell::Idle;
		}
	case ECombatState::Hitstun: return EFightingFrameBarCell::Hitstun;
	case ECombatState::Blockstun: return EFightingFrameBarCell::Blockstun;
	default: return EFightingFrameBarCell::Idle;
	}
}

FLinearColor FightingFrameBar::CellColor(EFightingFrameBarCell Cell)
{
	switch (Cell)
	{
	case EFightingFrameBarCell::Startup: return FLinearColor(0.10f, 0.80f, 0.25f, 1.0f);
	case EFightingFrameBarCell::Active: return FLinearColor(0.90f, 0.12f, 0.12f, 1.0f);
	case EFightingFrameBarCell::Recovery:
	case EFightingFrameBarCell::LinkWindow: return FLinearColor(0.95f, 0.80f, 0.10f, 1.0f);
	case EFightingFrameBarCell::Hitstun: return FLinearColor(0.42f, 0.12f, 0.62f, 1.0f);
	case EFightingFrameBarCell::Blockstun: return FLinearColor(0.72f, 0.55f, 0.95f, 1.0f);
	default: return FLinearColor(0.25f, 0.25f, 0.25f, 0.55f);
	}
}

bool FightingFrameBar::HasLinkMarker(EFightingFrameBarCell Cell)
{
	return Cell == EFightingFrameBarCell::LinkWindow;
}

float FightingFrameBar::CellWidth(int32 TotalFrames, float BarWidth, float MaxCellWidth)
{
	if (TotalFrames <= 0)
	{
		return MaxCellWidth;
	}
	return FMath::Min(MaxCellWidth, BarWidth / static_cast<float>(TotalFrames));
}

void FFightingFrameBarRecorder::Sample(double WorldTime, double PreviousWorldTime, EFightingFrameBarCell PlayerCell, EFightingFrameBarCell OpponentCell, bool bBothActionable)
{
	if (!bRecording)
	{
		// 雙方都可行動時沒有攻防，保留上一段結果讓教師講解；任一方離開可行動才開始新序列。
		if (bBothActionable)
		{
			return;
		}
		Reset();
		bRecording = true;
		// 取樣在 World Tick 結束時進行；起手是在上一個 Tick 之後（Slate 回呼或上一幀結算）送出，
		// 以上一個 Tick 的時間為起點，把起手當幀算成第 1 格，格數才符合「第 N 幀出判定」的記法；30 FPS 一次跨兩幀也適用。
		StartTime = FMath::Min(PreviousWorldTime, WorldTime);
	}
	else if (bBothActionable)
	{
		// 雙方都回到可行動：序列結束，不再追加 Idle 格，結果保留到下一段開始。
		bRecording = false;
		return;
	}
	// 以序列起點換算本次取樣所在的設計幀；一次跨越多幀時用同一類別補滿，格數才會等於經過的幀數。
	// 固定 60Hz 時每幀 Delta 是 float 的 1/60（略小於真值），累加誤差會讓剛好落在幀邊界的取樣算到前一格而少一格；
	// 與攻擊時間共用邊界容差吸收。
	const int32 FrameIndex = FMath::FloorToInt((WorldTime - StartTime + FFightingAttackTiming::BoundaryTolerance) * FrameBarDesignFramesPerSecond);
	const int32 LastIndex = FMath::Min(FrameIndex, FightingFrameBar::MaxFrames - 1);
	while (Tracks[0].Num() <= LastIndex)
	{
		Tracks[0].Add(PlayerCell);
		Tracks[1].Add(OpponentCell);
	}
}

void FFightingFrameBarRecorder::Reset()
{
	Tracks[0].Reset();
	Tracks[1].Reset();
	StartTime = -1.0;
	bRecording = false;
}
