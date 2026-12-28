// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeEvaluatorBase.h"
#include "StateTreeTaskBase.h"
#include "FightingCpuStateTree.generated.h"

class AFightingCpuCharacter;

/** 每個 StateTree 執行者獨有的距離記憶；數值全部綁定資產公開參數，不提供第二組預設。 */
USTRUCT()
struct FFightingCpuEvaluatorData
{
	GENERATED_BODY()
	/** 綁定 AI schema 的 Actor context，必須是目前被控制的 CPU。 */
	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AFightingCpuCharacter> Cpu = nullptr;
	/** 進入近戰的含入邊界，單位 cm，綁定 EnterDistance。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float EnterDistance = 0.0f;
	/** 退出近戰的排除邊界，單位 cm，必須大於進入值。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float ExitDistance = 0.0f;
	/** 正式接近的 cm/s 上限；在任何移動前一起驗證。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float ApproachSpeed = 0.0f;
	/** 完整攻擊收尾／失敗後的遊戲秒數，綁定同一份 WaitDuration 公開參數。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float WaitDuration = 0.0f;
	/** 新攻擊序列第一次觀察時可做防禦抽選的最大水平距離。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float DefenseDistance = 0.0f;
	/** 抽中後進入正式 Defense 前的遊戲秒數。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float DefenseReactionTime = 0.0f;
	/** 每個新序列至多一次的防禦機率，合法範圍 [0,1]。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float DefenseChance = 0.0f;
	/** CPU 已抽中且仍在反應時間內，StateTree 應優先選 DefensePrepare。 */
	UPROPERTY(EditAnywhere, Category = Output)
	bool bShouldDefensePrepare = false;
	/** CPU 反應時間完成且序列仍存活，StateTree 應優先選 Defense。 */
	UPROPERTY(EditAnywhere, Category = Output)
	bool bShouldDefend = false;
	/** 防禦週期與反應都收尾，StateTree 應進入既有 Wait。 */
	UPROPERTY(EditAnywhere, Category = Output)
	bool bShouldWaitAfterDefense = false;
	/** 正常資格、有效參數且距離未進入近戰時，供資產選擇接近狀態。 */
	UPROPERTY(EditAnywhere, Category = Output)
	bool bShouldApproach = false;
	/** 正常資格且已進入近戰時選擇攻擊；攻擊進行中不重新選狀態。 */
	UPROPERTY(EditAnywhere, Category = Output)
	bool bShouldAttack = false;
	/** 參數全部有效；無效時維持停止，避免失敗轉移忙迴圈。 */
	UPROPERTY(EditAnywhere, Category = Output)
	bool bParametersValid = false;
	/** 本次更新的共同正常行動資格，供停止狀態說明原因。 */
	UPROPERTY(EditAnywhere, Category = Output)
	bool bCanAct = false;
	/** 本次執行的遲滯記憶，TreeStart 清除，Task 重選不清除。 */
	bool bInMeleeRange = false;
	/** 相同無效設定只回報一次，有效後可再次回報下一次錯誤。 */
	bool bReportedInvalid = false;
};

/** 只計算正式對手的距離與行動資格；行動選擇、轉移及移動由 StateTree 資產與 Task 負責。 */
USTRUCT(meta = (DisplayName = "CPU 對手距離與資格"))
struct FFightingCpuEvaluator : public FStateTreeEvaluatorCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FFightingCpuEvaluatorData;
	/** 回傳每個 StateTree 各自保存的資料型別，不使用全域快取。 */
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	/** 所有根參數的唯一邊界驗證，供 Evaluator 與不依賴 World 的 Automation 共用。 */
	static bool AreParametersValid(float EnterDistance, float ExitDistance, float ApproachSpeed, float WaitDuration,
		float DefenseDistance, float DefenseReactionTime, float DefenseChance);
	/** 每次正式恢復清除近戰記憶，隨即以當前距離初始化。 */
	virtual void TreeStart(FStateTreeExecutionContext& Context) const override;
	/** 依同一 World 的對手位置及共同資格更新輸出，無效值不產生動作。 */
	virtual void Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};

/** DefensePrepare 與 Defense 共用的角色 context；決策記憶保留在 CPU，不放在 Task instance。 */
USTRUCT()
struct FFightingCpuDefenseTaskData
{
	GENERATED_BODY()
	/** AI schema 提供的目前 CPU；無效時 Task 失敗，不能替別的 Pawn 推進狀態。 */
	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AFightingCpuCharacter> Cpu = nullptr;
};

/** 只呈現並推進角色端正式防禦週期，不自行扣血、抽選或播放反應。 */
USTRUCT(meta = (DisplayName = "CPU 防禦階段"))
struct FFightingCpuDefenseTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FFightingCpuDefenseTaskData;
	/** true 用於 DefensePrepare，false 用於 Defense。 */
	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bPrepare = true;
	/** 回傳只有 CPU context 的 instance data 型別；防禦決策仍保存在角色。 */
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	/** 進入時撤回接近並更新唯讀階段文字；不抽選或播放反應。 */
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	/** 依角色端生命週期決定 Running／Succeeded／Failed，讓資產 transition 保持唯一流程來源。 */
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};

/** 接近／停止 Task 的綁定資料，資產以同一 Evaluator 輸出管理狀態選擇。 */
USTRUCT()
struct FFightingCpuMoveTaskData
{
	GENERATED_BODY()
	/** schema 的 CPU Actor，退出任務時也只清理此角色自己的輸入。 */
	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AFightingCpuCharacter> Cpu = nullptr;
	/** 綁定 Evaluator；改變時讓目前任務完成，由資產回到選擇入口。 */
	UPROPERTY(EditAnywhere, Category = Input)
	bool bShouldApproach = false;
	/** 綁定同一公開 ApproachSpeed，不在 Controller 或角色上保存可編輯副本。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float ApproachSpeed = 0.0f;
	/** 綁定 Evaluator 的完整參數驗證結果，供唯讀階段觀察。 */
	UPROPERTY(EditAnywhere, Category = Input)
	bool bParametersValid = false;
	/** 綁定共同正常資格，區分近戰停止與攻擊／空中鎖定。 */
	UPROPERTY(EditAnywhere, Category = Input)
	bool bCanAct = false;
};

/** 單一狀態的直線移動或停止動作；不尋路、不改配對，不決定下一個狀態。 */
USTRUCT(meta = (DisplayName = "CPU 接近或停止"))
struct FFightingCpuMoveTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FFightingCpuMoveTaskData;
	/** 此節點是接近動作或停止動作；由資產的兩個狀態分別設定。 */
	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bApproach = false;
	/** 提供每個任務實例的 context 與 bound inputs。 */
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	/** 進場只開始動作，不同幀連續完成，避免無效狀態忙迴圈。 */
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	/** 資格改變時完成，交由 StateTree 的 OnStateCompleted 轉移重新選擇。 */
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	/** 離開接近狀態或停止整棵樹都撤回正式輸入與速度覆寫。 */
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** 攻擊任務只保存是否正在追蹤本組；序列及一次後續紀錄由 CPU 保存，重選不得重設。 */
USTRUCT()
struct FFightingCpuAttackTaskData
{
	GENERATED_BODY()
	/** AI schema 的 CPU context；不自行搜尋或改配對。 */
	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AFightingCpuCharacter> Cpu = nullptr;
	/** 本次起手 Started 才等待攻擊收尾；拒絕者下一 Tick 完成並由資產轉入等待。 */
	bool bStarted = false;
};

/** 起手後觀察共同 Preorder 並最多提交一次後續；共同序列完整收尾後由資產轉入等待。 */
USTRUCT(meta = (DisplayName = "CPU 攻擊組"))
struct FFightingCpuAttackTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FFightingCpuAttackTaskData;
	/** 每個執行者獨立保存本次起手結果。 */
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	/** 進場撤回追趕；已有本組則延續觀察，否則從即時候選起手，不在同幀重試其他招式。 */
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	/** 本組存活時觀察一次後續；只認共同序列完整結束，不把 Active／Link 結束當作完成。 */
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};

/** 遊戲時間等待的每次實例資料；StateTree 停止時自然丟棄截止時間。 */
USTRUCT()
struct FFightingCpuWaitTaskData
{
	GENERATED_BODY()
	/** 供世界遊戲時間及唯讀觀察使用的正式 CPU。 */
	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AFightingCpuCharacter> Cpu = nullptr;
	/** 綁定根參數 WaitDuration，無可編輯副本或本地預設。 */
	UPROPERTY(EditAnywhere, Category = Input)
	float WaitDuration = 0.0f;
	/** 以 World GetTimeSeconds 記錄，暫停與 wall-clock 停頓不會額外消耗。 */
	double Deadline = 0.0;
};

/** 停止主動追趕直到遊戲時間截止；到期後由資產回到距離／資格選擇入口。 */
USTRUCT(meta = (DisplayName = "CPU 決策等待"))
struct FFightingCpuWaitTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FFightingCpuWaitTaskData;
	/** 每次進入等待保存自己的遊戲時間截止值。 */
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	/** 完整收尾後才開始計時；無效等待參數保持停止，避免完成轉移忙迴圈。 */
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	/** 以世界遊戲時間更新剩餘秒數，到期才完成，不因距離改變提早追趕。 */
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	/** 停用或完成後清除唯讀倒數，不留下前一輪等待顯示。 */
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
