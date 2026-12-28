// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingCpuStateTree.h"
#include "FightingCpuCharacter.h"
#include "StateTreeExecutionContext.h"
#include "TndaFighter.h"
#include "Engine/World.h"

void FFightingCpuEvaluator::TreeStart(FStateTreeExecutionContext& Context) const
{
	// 重新啟動只清本次執行的遲滯與警告記憶；落在兩門檻之間時，應從「尚未進近戰」重新判斷。
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.bInMeleeRange = false;
	Data.bReportedInvalid = false;
	if (IsValid(Data.Cpu)) { Data.Cpu->StartAIDefenseControl(); }
	// 初次選狀態前先產生有效輸出，不等下一幀才取得距離與共同資格。
	Tick(Context, 0.0f);
}

bool FFightingCpuEvaluator::AreParametersValid(
	float EnterDistance,
	float ExitDistance,
	float ApproachSpeed,
	float WaitDuration,
	float DefenseDistance,
	float DefenseReactionTime,
	float DefenseChance)
{
	return FMath::IsFinite(EnterDistance) && FMath::IsFinite(ExitDistance)
		&& FMath::IsFinite(ApproachSpeed) && FMath::IsFinite(WaitDuration)
		&& FMath::IsFinite(DefenseDistance) && FMath::IsFinite(DefenseReactionTime)
		&& FMath::IsFinite(DefenseChance)
		&& EnterDistance > 0.0f && ExitDistance > EnterDistance
		&& ApproachSpeed > 0.0f && WaitDuration > 0.0f
		&& DefenseDistance >= 0.0f && DefenseReactionTime >= 0.0f
		&& DefenseChance >= 0.0f && DefenseChance <= 1.0f;
}

void FFightingCpuEvaluator::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	// 1. 距離、移動、等待與防禦三參數必須整組有效；無效時整棵正式 AI 沿用停止政策。
	Data.bParametersValid = AreParametersValid(Data.EnterDistance, Data.ExitDistance, Data.ApproachSpeed,
		Data.WaitDuration, Data.DefenseDistance, Data.DefenseReactionTime, Data.DefenseChance);
	// 同一段持續無效期間只警告一次；恢復有效後再出錯，才重新回報，避免逐幀洗版。
	if (!Data.bParametersValid && !Data.bReportedInvalid)
	{
		UE_LOG(LogTndaFighter, Warning,
			TEXT("CPU AI invalid StateTree parameters: enter=%g exit=%g speed=%g wait=%g defense_distance=%g defense_time=%g defense_chance=%g"),
			Data.EnterDistance, Data.ExitDistance, Data.ApproachSpeed, Data.WaitDuration,
			Data.DefenseDistance, Data.DefenseReactionTime, Data.DefenseChance);
	}
	Data.bReportedInvalid = !Data.bParametersValid;
	// 2. 先撤回本幀的行動輸出再檢查對手，避免提早返回時沿用上一幀的接近／攻擊要求。
	Data.bCanAct = IsValid(Data.Cpu) && Data.Cpu->IsInNormalGroundState();
	AFightingCharacter* Opponent = IsValid(Data.Cpu) ? Data.Cpu->GetOpponent() : nullptr;
	Data.bShouldApproach = false;
	Data.bShouldAttack = false;
	Data.bShouldDefensePrepare = false;
	Data.bShouldDefend = false;
	Data.bShouldWaitAfterDefense = false;
	if (!IsValid(Opponent) || !Data.bParametersValid)
	{
		if (IsValid(Data.Cpu)) { Data.Cpu->ClearAIDefenseState(true); }
		return;
	}
	// 3. 高度差不納入距離；空中能否行動已由共同資格處理。中間區間不寫入，才能保留遲滯記憶。
	const float Distance = FVector::Dist2D(Data.Cpu->GetActorLocation(), Opponent->GetActorLocation());
	if (Distance <= Data.EnterDistance) { Data.bInMeleeRange = true; }
	else if (Distance > Data.ExitDistance) { Data.bInMeleeRange = false; }
	Data.Cpu->AIDistance = Distance;
	Data.Cpu->bAIInMeleeRange = Data.bInMeleeRange;
	Data.Cpu->UpdateAIDefenseDecision(
		Data.bCanAct && Distance <= Data.DefenseDistance,
		Data.DefenseReactionTime,
		Data.DefenseChance);
	Data.bShouldDefensePrepare = Data.Cpu->IsAIDefensePreparing();
	Data.bShouldDefend = Data.Cpu->IsAIDefending();
	Data.bShouldWaitAfterDefense = Data.Cpu->IsAIDefenseWaitPending();
	const bool bDefenseBlocksNormalAction = Data.Cpu->IsAIDefenseCycleActive();
	Data.bShouldApproach = !bDefenseBlocksNormalAction && Data.bCanAct && !Data.bInMeleeRange;
	// 4. 已開始的 AI 攻擊組仍須被追蹤到完整收尾，不因攻擊鎖或對手退開而改成接近。
	// 這些輸出只供資產選狀態；Evaluator 本身不移動、不送招，也不強制中斷等待 Task。
	Data.bShouldAttack = Data.Cpu->IsAIAttackGroupActive()
		|| (!bDefenseBlocksNormalAction && Data.bCanAct && Data.bInMeleeRange);
}

EStateTreeRunStatus FFightingCpuDefenseTask::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Cpu)) { return EStateTreeRunStatus::Failed; }
	Data.Cpu->StopAIApproach();
	Data.Cpu->AIStage = bPrepare ? TEXT("DefensePrepare") : TEXT("Defense");
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FFightingCpuDefenseTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Cpu)) { return EStateTreeRunStatus::Failed; }
	if (bPrepare)
	{
		switch (Data.Cpu->AIDefensePhase)
		{
		case EFightingCpuDefensePhase::Preparing:
			Data.Cpu->StopAIApproach();
			Data.Cpu->AIStage = TEXT("DefensePrepare");
			return EStateTreeRunStatus::Running;
		case EFightingCpuDefensePhase::Defending:
			return EStateTreeRunStatus::Succeeded;
		case EFightingCpuDefensePhase::Finishing:
			Data.Cpu->StopAIApproach();
			Data.Cpu->AIStage = TEXT("DefensePrepare");
			return EStateTreeRunStatus::Running;
		default:
			return EStateTreeRunStatus::Failed;
		}
	}

	switch (Data.Cpu->AIDefensePhase)
	{
	case EFightingCpuDefensePhase::Defending:
	case EFightingCpuDefensePhase::Finishing:
		Data.Cpu->StopAIApproach();
		Data.Cpu->AIStage = TEXT("Defense");
		return EStateTreeRunStatus::Running;
	case EFightingCpuDefensePhase::WaitPending:
		return EStateTreeRunStatus::Succeeded;
	default:
		return EStateTreeRunStatus::Failed;
	}
}

EStateTreeRunStatus FFightingCpuMoveTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// 選擇當幀不做完成轉移；即使資料於該幀改變，也等下一個 Tick 再選擇。
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Cpu))
	{
		// 同一 Task 同時供 Approach 與 Hold 使用；只在節點用途與本幀意圖一致時送接近輸入。
		if (bApproach && Data.bShouldApproach) { Data.Cpu->ApplyAIApproach(Data.ApproachSpeed); }
		else { Data.Cpu->StopAIApproach(); }
	}
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FFightingCpuMoveTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Cpu)) { return EStateTreeRunStatus::Failed; }
	// 1. 接近意圖與節點用途不符時返回選擇入口；Hold 恢復正常資格時也必須放行，
	// 即使已在近戰、不需要接近，仍要讓 Root 有機會選到 Attack。
	if (Data.bShouldApproach != bApproach || (!bApproach && Data.bCanAct && Data.bParametersValid))
	{
		Data.Cpu->StopAIApproach();
		return EStateTreeRunStatus::Succeeded;
	}
	// 2. 仍留在本節點時才維持單幀動作與觀察值；Succeeded 之後的去向由資產轉移決定。
	Data.Cpu->AIStage = !Data.bParametersValid ? TEXT("InvalidParameters") : !Data.bCanAct ? TEXT("Locked")
		: bApproach ? TEXT("Approach") : TEXT("Near");
	if (bApproach) { Data.Cpu->ApplyAIApproach(Data.ApproachSpeed); }
	else { Data.Cpu->StopAIApproach(); }
	return EStateTreeRunStatus::Running;
}

void FFightingCpuMoveTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// 正常轉移與整棵樹停止都會走退出清理，避免本幀尚未被 Movement 消耗的接近輸入外溢。
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Cpu)) { Data.Cpu->StopAIApproach(); }
}

EStateTreeRunStatus FFightingCpuAttackTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// 1. Task 只保存本次是否接到攻擊組；序列身分與後續嘗試記錄留在 CPU，重選不會重設它們。
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.bStarted = false;
	if (IsValid(Data.Cpu))
	{
		// 2. 先撤回追趕，再嘗試新起手或接回既有攻擊組；此處只呼叫一次，不輪流試其他候選。
		Data.Cpu->StopAIApproach();
		Data.bStarted = Data.Cpu->TryStartAIAttack() == EFightingCommandResult::Started;
		Data.Cpu->AIStage = Data.bStarted ? TEXT("Attack") : TEXT("NoAttack");
	}
	// 拒絕也先 Running，下一 Tick 才完成並由資產轉入 Wait，避免同幀完成／重選形成連試。
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FFightingCpuAttackTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	// 共同序列在 Buffered 交接、第二招與最後淡出期間都存活；不能用 Link Disable 或招式 ID 改變判定完成。
	if (IsValid(Data.Cpu) && Data.bStarted && Data.Cpu->IsAIAttackGroupActive())
	{
		// 每幀觀察窗口，但 CPU 端的一次嘗試旗標保證最多提交一次，Task 不自行重建預約。
		Data.Cpu->TrySubmitAIFollowup();
		return EStateTreeRunStatus::Running;
	}
	// 無候選／起手被拒絕，或共同攻擊已完整結束，都由資產的完成轉移進入同一段決策等待。
	return EStateTreeRunStatus::Succeeded;
}

EStateTreeRunStatus FFightingCpuWaitTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Cpu))
	{
		Data.Cpu->StopAIApproach();
		Data.Cpu->ConsumeAIDefenseWaitPending();
		// 進入 Wait 才以當下遊戲秒數建立期限；攻擊播放與取消淡出的時間不抵扣等待。
		// World 時間受暫停影響，無須自行累加真實時間或在恢復時補扣。
		Data.Deadline = Data.Cpu->GetWorld()->GetTimeSeconds() + Data.WaitDuration;
		Data.Cpu->AIWaitRemaining = Data.WaitDuration;
		Data.Cpu->AIStage = TEXT("Waiting");
	}
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FFightingCpuWaitTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	// 無效條件保持等待，不回傳完成以免資產反覆重入攻擊；控制權失效另由 Controller 停樹清理。
	if (!IsValid(Data.Cpu) || !FMath::IsFinite(Data.WaitDuration) || Data.WaitDuration <= 0.0f)
	{
		return EStateTreeRunStatus::Running;
	}
	// Wait 期間觀察到新的合格威脅並抽中後，立即回 Root，讓 DefensePrepare 優先接手。
	if (Data.Cpu->IsAIDefensePreparing() || Data.Cpu->IsAIDefending())
	{
		return EStateTreeRunStatus::Succeeded;
	}
	// 等待只比較遊戲時間，不因對手走遠而提前結束；到期後才交還 Root 重新評估距離與資格。
	Data.Cpu->AIWaitRemaining = FMath::Max(0.0, Data.Deadline - Data.Cpu->GetWorld()->GetTimeSeconds());
	return Data.Cpu->AIWaitRemaining > 0.0f ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Succeeded;
}

void FFightingCpuWaitTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// 正常到期與手動停樹都清掉舊倒數；再次啟用時會重新 EnterState 建立期限，不沿用舊等待。
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Cpu)) { Data.Cpu->AIWaitRemaining = 0.0f; }
}
