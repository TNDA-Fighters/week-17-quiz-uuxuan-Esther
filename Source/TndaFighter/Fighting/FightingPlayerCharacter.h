// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FightingCharacter.h"
#include "FightingFrameBar.h"
#include "FightingPlayerCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UInputAction;
struct FInputActionValue;
class UWidgetComponent;

/** 玩家目前相對方向語意改變時發布的新值；不保存歷史事件。 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRelativeDirectionChanged, ERelativeDirection, NewDirection);

/** Combat Debug 面板的一個欄位（一行）：Key 以灰色畫在欄位名欄、Value 依語意上色畫在值欄。只供除錯顯示。 */
struct FFightingDebugField
{
	FString Key;
	FString Value;
};

/**
 * Combat Debug 面板的一個分段：Label 是分段標題，Fields 在標題下方縮排、一個欄位一行。
 * 面板第一段的 Label 是角色名稱（1P／CPU），以較大字型與標題色繪製。
 */
struct FFightingDebugRow
{
	FString Label;
	TArray<FFightingDebugField> Fields;
};

/**
 * 本機玩家操作的格鬥角色。
 *
 * 原生類別負責移動輸入、相對格鬥攝影機的方向換算，以及一對一地面推擠的單一解算點。
 * 推擠只讀取雙方主動移動意圖；被動位移不會偽造成輸入，因此待機角色可保持待機動畫。
 */
UCLASS(abstract)
class AFightingPlayerCharacter : public AFightingCharacter
{
	GENERATED_BODY()
	
protected:
	/** 清方向、Frame Bar 與取樣時間；保留 Canvas／World 訂閱、輸入按鍵及 Debug 設定。 */
	virtual void ResetRoundCombat() override;

	/** 輸出 Vector2D 的 Enhanced Input 移動動作；X 為左右、Y 為前後。 */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* MoveAction;

	/** 第一個 Boolean 攻擊動作對應 X；只綁 Started，未指定時保留既有移動。 */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> AttackAction;

	/** 第二個 Boolean 攻擊動作對應 Y；與第一個動作各自按一次嘗試一次，不形成組合或佇列。 */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> AttackAction2;

public:
	
	/** 設定碰撞膠囊、移動速度與供其他系統辨識玩家的 Actor Tag。 */
	AFightingPlayerCharacter();

	/** 玩家另要求有效 Controller，通過後沿用共同攻擊入口；失去控制權時不接受新攻擊。 */
	virtual EFightingCommandResult SubmitCommand(FName Command, const TArray<int32>& Directions) override;

	/** 結算即清除方向快照，不等待下一次硬體移動事件。 */
	virtual void CloseRoundCombat() override;

protected:

	/** 接收 Enhanced Input 值並轉送到共用的 `DoMove` 入口。 */
	void Move(const FInputActionValue& Value);

	/** Enhanced Input 移動動作結束或取消時，立刻移除推擠意圖，避免鬆鍵後仍推動對手。 */
	void StopMove(const FInputActionValue& Value);

	/** Started 每次只送一次 X／Y 與當幀合成方向，是否預約或接招由共同入口判斷。 */
	void Attack(const FInputActionValue& Value, FName Command);

	/** 成功出招只清推擠意圖，保留當下方向語意供攻擊期間繼續更新。 */
	virtual void ClearAttackMovementIntent() override;

	/** 失去 Controller 時清除移動與方向並請求攻擊淡出，不自動重新 Possess。 */
	virtual void UnPossessed() override;

public:

	/**
	 * 處理硬體輸入或 UI 傳入的移動軸值。
	 * 方向以啟用中的格鬥攝影機為準；攻擊中仍更新相對方向，但不產生主動移動或推擠。
	 * Controller 忽略移動時清方向與意圖，教學情境可成對取得／釋放既有輸入控制。
	 */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoMove(float Right, float Forward);

	/** 每次直接讀 Enhanced Input 與雙方位置；輸入無效、非 Fight 或 Controller 忽略移動時回傳 Neutral。 */
	ERelativeDirection GetLiveInputRelativeDirection() const;

	/**
	 * 玩家防禦意圖的純資格矩陣：有 PlayerController、落地、戰鬥狀態非 Attacking／Hitstun／KnockedOut／Victory
	 * （Neutral、Defending 與 Blockstun 皆可）且即時方向為相對後退 4。即時輸入取樣與地面狀態由執行期入口提供。
	 */
	static bool EvaluateBackwardGuardEligibility(
		bool bHasControl,
		bool bGrounded,
		ECombatState State,
		ERelativeDirection Direction);
	/** 與正式資格同一優先序的第一個不成立原因（NoControl／Airborne／狀態名／Direction）；None 代表可後退防禦。 */
	static FName GetBackwardGuardBlockReason(
		bool bHasControl,
		bool bGrounded,
		ECombatState State,
		ERelativeDirection Direction);
	/** Combat Debug 唯讀摘要：即時方向、資格原因、目前意圖來源與最近一次 Guard／Hit；意圖與結算呼叫同一判定。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Debug")
	FString GetBackwardGuardDebugText() const;

	/** 目前移動輸入相對於配對對手的 4／6／Neutral；移動結束時回到 Neutral。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Input|Relative Direction")
	ERelativeDirection CurrentRelativeDirection = ERelativeDirection::Neutral;

	/** 只在 `CurrentRelativeDirection` 語意實際改變時發布，不會因站位變更回頭重播舊值。 */
	UPROPERTY(BlueprintAssignable, Category = "Input|Relative Direction")
	FOnRelativeDirectionChanged OnRelativeDirectionChanged;

	/**
	 * 顯示戰鬥幀相關資訊；Class Default 預設關閉，Console `tnda.Debug.ShowCombatDebug` 可改執行中 instance。
	 * 世界幾何（Hurtbox／Hitbox、判定軌跡、命中標記）每幀由 Tick 繪製；Canvas 另畫上方置中的 Frame Bar，
	 * 以及貼齊畫面左側（1P）與右側（CPU）的直式文字面板。攝影機與操控方向的幾何改由 `bShowCameraDebug` 控制。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fighting Debug")
	bool bShowCombatDebug = false;

	/**
	 * 顯示攝影機與操控方向的世界幾何：雙方連線、4／6／中立方向球、戰鬥中點、畫面右向箭頭、對手方向與目標 Yaw 箭頭。
	 * Class Default 預設關閉，Console `tnda.Debug.ShowCameraDebug` 可改執行中 instance；與 `bShowCombatDebug` 互相獨立。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fighting Debug")
	bool bShowCameraDebug = false;

	/**
	 * 以文字輸出目前（或最近一次）Frame Bar 的一條時間軸，供 PIE 腳本逐格核對：0＝1P、1＝對手；
	 * 每格一個字元：`.` 空、`S` Startup、`A` Active、`R` 後搖、`L` 接招窗口、`H` Hitstun、`B` Blockstun。Shipping 回傳空字串。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Debug")
	FString GetFrameBarTrackText(int32 Index) const;

protected:

	/** 角色進入遊戲世界時註冊 Combat Debug 的 Canvas 繪製回呼（非 Shipping）。 */
	virtual void BeginPlay() override;

	/**
	 * 在 PrePhysics 解算當前 1P 與 CPU 的地面推擠，再讓 PostPhysics 的格鬥攝影機處理最大距離限制。
	 * 只有此角色執行一對一解算，避免兩名角色同時對同一接觸施加重複位移。
	 */
	virtual void Tick(float DeltaSeconds) override;

	/** 角色離開世界時解除 Canvas 繪製回呼，再沿用父類結束流程。 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 綁定移動的持續／結束事件；兩個有效 AttackAction 各以 Started 綁定單次攻擊。 */
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	/** 即時後退輸入與假定狀態的資格都成立時為 PlayerBackward；每幀更新 Defending、命中當下與回待機都經它。 */
	virtual EFightingDefenseSource EvaluateDefenseIntentAs(ECombatState AssumedState) const override;

private:
	/** 一次讀取 MoveAction，並用當下攝影機與位置重算水平相對方向；正式忽略移動時回傳無輸入。 */
	bool TrySampleMoveAction(FVector2D& OutMoveValue, ERelativeDirection& OutRelativeDirection) const;

	/** 用目前攝影機與配對位置將當幀移動軸換成方向集合；不依賴前一幀 DoMove 快照。 */
	TArray<int32> SampleAttackDirections() const;

	/** 更新目前相對方向並在值改變時發布通知；相同值不重複廣播。 */
	void SetCurrentRelativeDirection(ERelativeDirection NewDirection);

	/**
	 * 解算接觸中兩名地面角色的推擠、對頂與同向追上。
	 * 相向意圖會停止額外位移；單方朝向意圖以 Capsule Sweep 取得可行分量，再讓推動者同步跟上實際位移。
	 */
	void ResolveGroundPushInteraction(float DeltaSeconds);

	/** `bShowCombatDebug` 開啟時，以一幀 Debug Draw 顯示 Hurtbox／Hitbox、判定軌跡與命中標記；Shipping 組態不繪製。 */
	void DrawCombatDebug() const;
	/** `bShowCameraDebug` 開啟時，以一幀 Debug Draw 顯示攝影機與操控方向的幾何；Shipping 組態不繪製。 */
	void DrawCameraDebug() const;
	/**
	 * UDebugDrawService 的 Canvas 回呼：把 1P 與 CPU 各畫成一個直式半透明面板，分別貼齊畫面左右兩側並靠底；
	 * 一個欄位一行，欄位名灰色、值依語意上色並各自對齊。時間狀態另成一行方塊貼在 1P 面板正上方。
	 * 只讀 Gameplay 狀態；開關關閉時不畫。
	 */
	void DrawCombatDebugCanvas(class UCanvas* Canvas, class APlayerController* PlayerController);
	/** 組出 1P（含 GameMode 回合資料、Input 與 Guard）及 CPU（含 AI 與 Defense）面板；對手無效時 CPU 只有提示。 */
	void BuildCombatDebugRows(TArray<FFightingDebugRow>& OutPlayerRows, TArray<FFightingDebugRow>& OutCpuRows) const;
	/** UDebugDrawService 註冊句柄；EndPlay 解除，避免角色銷毀後仍被 viewport 回呼。 */
	FDelegateHandle CombatDebugDrawHandle;

#if !UE_BUILD_SHIPPING
	/**
	 * 每幀（World Tick 結束時）取樣 1P 與對手的戰鬥狀態寫入 Frame Bar（Week 11）。只讀狀態、不參與判定；
	 * 關閉 Combat Debug 時仍記錄，開啟當下就能看到最近一段攻防。對手失效時清空。
	 */
	void SampleFrameBar();
	/**
	 * Canvas 回呼的一部分：在畫面上方置中畫上下堆疊的兩條 Frame Bar（1P 在上、對手在下，同一 X 起點讓時間軸對齊），
	 * 右側為各自視角的幀優勢數字（有利藍、不利紅、平手白），並在受擊方頭頂畫約 1 秒的命中分類標籤。
	 * 數字只顯示屬於目前序列的定案結果，連段中不顯示。
	 */
	void DrawFrameBars(class UCanvas* Canvas) const;
	/** 1P 與對手共用時間軸的 Frame Bar 紀錄；只供 Debug 顯示。 */
	FFightingFrameBarRecorder FrameBarRecorder;
	/**
	 * Combat Debug 各面板（0＝1P、1＝CPU）值欄出現過的最大邏輯寬度。只增不減，
	 * 面板才不會隨數值長短每幀縮放跳動；角色存活期間保留，只供 Debug 排版。
	 */
	TMap<int32, float> CombatDebugPanelValueWidths;
	/** World Tick 結束時取樣 Frame Bar：命中結算、硬直計時與收招都已完成，讀到的是本幀最終狀態。 */
	void HandleWorldTickEndForFrameBar(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	/** 上一次取樣的 World 時間；新序列以它為起點，才能把起手當幀算進 Frame Bar。 */
	double LastFrameBarSampleTime = -1.0;
	/** OnWorldTickEnd 註冊句柄；EndPlay 解除。 */
	FDelegateHandle FrameBarTickHandle;
#endif

	/**
	 * 由輸入回呼保存到本幀結束的 1P 地面意圖。
	 * CharacterMovement 在 PostPhysics 前已消耗 CurrentAcceleration，因此推擠解析不能再從它讀取 1P 輸入。
	 */
	FVector GroundPushIntent = FVector::ZeroVector;

	/** 與 `GroundPushIntent` 對應的類比輸入比例，範圍為 0 到 1。 */
	float GroundPushInputScale = 0.0f;

};
