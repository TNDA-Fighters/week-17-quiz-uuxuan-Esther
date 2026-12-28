// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "FightingCpuController.generated.h"

class UStateTreeAIComponent;
class AFightingCpuCharacter;

/**
 * CPU 對手使用的 AI Controller 基底。
 *
 * 只管理唯一 StateTree 元件、啟用意圖與控制生命週期；距離判定和行動選擇由資產中的節點執行。
 * Possess 不能代表開場已定位，須等待 GameMode 通知與合法雙向配對。
 */
UCLASS(abstract)
class AFightingCpuController : public AAIController
{
	GENERATED_BODY()

public:

	/** 設定 AI 啟動時機與 Controller 是否跟隨 Pawn。 */
	AFightingCpuController();

	/** 保存正式 AI 意圖；重複值不重啟，停用清移動與預約但讓本招自然播完。 */
	UFUNCTION(BlueprintCallable, Category = "CPU AI")
	void SetAIEnabled(bool bEnabled);

	/** 唯讀正式意圖，不受測試移動暫時覆蓋影響。 */
	UFUNCTION(BlueprintPure, Category = "CPU AI")
	bool IsAIEnabled() const { return bAIEnabled; }
	/** 唯讀控制仲裁原因：NotReady／RoundInactive／Versus（雙人對戰由 2P 操作）／ManualOff／TestMovement，None 表示可由 StateTree 執行。
	 * 不包含攻擊或空中的行動鎖，這些資格由執行中的 StateTree 處理；查詢不啟停流程。
	 */
	FName GetAIControlBlockReason() const;

	/** 由角色每幀仲裁就緒與控制來源；只啟停元件，不選狀態或送招。 */
	void RefreshAIControl();

	/** 角色離開世界或失去控制時清理；取消透過共同入口並保留完整淡出鎖定。 */
	void ReleaseAIControl(AFightingCpuCharacter* Cpu, bool bCancelAttack);

	/** 正式 StateTree 執行者；Blueprint 只配置其 StateTreeRef，不新增第二個元件。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CPU AI")
	TObjectPtr<UStateTreeAIComponent> StateTree;

protected:

	/** 接管後建立 Tick 前置關係；開場／配對完成前不啟動。 */
	virtual void OnPossess(APawn* InPawn) override;
	/** 父類清除 Pawn 前先停止 StateTree、移動、預約與攻擊。 */
	virtual void OnUnPossess() override;
	/** 世界結束前釋放任務，不留下跨 PIE 的引用或回呼。 */
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;

private:
	/** 使用者最後一次正式啟用意圖，預設 on；測試覆蓋不改寫它。 */
	bool bAIEnabled = true;
	/** 區分未啟動與已取得控制；避免每幀重設 StateTree 及距離遲滯。 */
	bool bOwnsAIControl = false;
};
