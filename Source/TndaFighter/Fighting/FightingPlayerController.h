// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "FightingRoundTypes.h"
#include "FightingHUDState.h"
#include "UI/SystemMessageBox.h"
#include "UI/TndaUILayerStack.h"
#include "FightingPlayerController.generated.h"

class UInputMappingContext;
class AFightingGameMode;
class UFightingHealthComponent;
class UFightingBattleHUD;
class UAudioComponent;
class AFightingFeedbackPreviewActor;

/**
 * 本機格鬥玩家的控制中樞。
 *
 * 負責掛載 Enhanced Input Mapping Context，以及提供實際 View Target 的格鬥相機旋轉。
 * 非 Shipping 組態另負責除錯熱鍵（暫停、變速、逐格、切換 Combat Debug）與逐格的單幀時間狀態。
	 * 管理單份正式 HUD、資料訂閱與結果介面層；輸入與焦點由本機玩家堆疊管理；兩種重設規則及角色復原由 GameMode 處理。
 */
UCLASS(abstract, Config="Game")
class AFightingPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	/** 停用引擎自動選鏡，由 GameMode 在雙方定位後指定 View Target。 */
	AFightingPlayerController();
	/** 開場配對完成或 UI 重新掛載時，清舊來源、接正式事件並補快照；重複呼叫不新增 HUD。 */
	UFUNCTION(BlueprintCallable, Category="Fighting UI")
	void RefreshBattleHUD();
	/** 唯一正式 HUD，供畫面及生命週期觀察；建立前或清理後為空。 */
	UPROPERTY(BlueprintReadOnly, Transient, Category="Fighting UI")
	TObjectPtr<UFightingBattleHUD> BattleHUD;
	/** 顯示共用模態訊息；已有視窗、非本機或類別未設定時回傳 false，不替換文字或 callback。確認後先清理再執行行為。 */
	UFUNCTION(BlueprintCallable, Category="System UI")
	bool ShowSystemMessageBox(const FText& Title, const FText& Message, FSystemMessageConfirmed Confirmed);
	/** 執行期停用時立即停止 UI 短音，正式按鈕與訊息框操作仍照常受理。 */
	UFUNCTION(BlueprintCallable, Category="Fighting UI|Feedback")
	void SetUiSoundsEnabled(bool bEnabled);
#if !UE_BUILD_SHIPPING
	/** 教師預覽只操作獨立展示物件；非法種類或招式保持原預覽不變。 */
	bool PlayFeedbackPreview(FName Kind, int32 AttackIndex);
	/** 只清本 Controller 的展示物件，正式音樂、UI 與角色表現各自維持原生命週期。 */
	void StopFeedbackPreview();
#endif
	/** 所有組態均解除 HUD 與資料訂閱；非 Shipping 另還原除錯時間。 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	
protected:
	/** 指定含 PlayerHealthBar／CpuHealthBar 的 Widget Blueprint；未設定時只記錄錯誤。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI")
	TSubclassOf<UFightingBattleHUD> BattleHUDClass;
	/** 共用訊息框 WBP，包含全畫面遮罩與 TitleText／MessageText／ConfirmButton。 */
	UPROPERTY(EditDefaultsOnly, Category="System UI")
	TSubclassOf<USystemMessageBox> SystemMessageBoxClass;

	/** 本機玩家啟用的 Enhanced Input Mapping Context；全部以優先權 0 加入。 */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> DefaultMappingContexts;

	/** 將預設 Mapping Context 掛到本機 LocalPlayer 的 Enhanced Input Subsystem。 */
	virtual void SetupInputComponent() override;
	/** 雙人對戰用：回傳移除 ↑ ↓ ← → 的執行期 Context 副本（方向鍵改由 2P 使用）；來源無效時原樣回傳。 */
	UInputMappingContext* MakeVersusMappingContext(UInputMappingContext* Source);
	/** 執行期副本的 GC 持有者；只存在本 Controller（本局）期間。 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInputMappingContext>> VersusMappingContexts;

	/** 開始時掛載正式 HUD；配對未完成由 GameMode 補接。非 Shipping 教學結果另由 Tick 補接。 */
	virtual void BeginPlay() override;

private:
#if !UE_BUILD_SHIPPING
	/** 唯一活動展示物件；不延長角色或 GameMode 的生命週期。 */
	TWeakObjectPtr<AFightingFeedbackPreviewActor> FeedbackPreview;
	/** 預覽開始時的正式 Match 身分；變更時即清理。 */
	int32 PreviewMatch = 0;
	/** 預覽開始時的正式 Round 身分；變更時即清理。 */
	int32 PreviewRound = 0;
#endif
	/** 僅成功操作才呼叫；回選單 click 跨切圖自動播畢，其餘短音由 Controller 清理。 */
	void PlayUiSound(bool bPopup, bool bPersistAcrossLevelTransition = false);
	/** World 結束或執行期停用時停止非跨切圖短音。 */
	void StopUiSounds();
	/** 短音自動銷毀，弱參照只用於生命週期清理。 */
	TArray<TWeakObjectPtr<UAudioComponent>> UiAudioComponents;
	/** 每種缺素材只警告一次，避免連續操作刷 Log。 */
	TSet<FName> MissingUiSoundWarnings;
	/** 執行期 UI 聲音開關，不改既有按鈕資格。 */
	bool bUiSoundsEnabled = true;
	/** 一般訊息憑證；畫面與行為由堆疊持有，來源失效或 EndPlay 彈出並捨棄行為。 */
	FTndaUILayerHandle MessageLayer;
	/** 整場結果返回 entry，先撤結果輸入再清理舊對局。 */
	UFUNCTION()
	void HandleMenuRequested();
	/** 正式 Esc／HUD 意圖開啟 HUD 暫停層；已有模態或交接時拒絕。 */
	UFUNCTION()
	void ShowPauseMenu();
	/** HUD 上的〈離開〉關閉暫停層，從原對戰／結算焦點接續。 */
	UFUNCTION()
	void HandleResumeRequested();
	/** 結算與暫停選單共用切換音效入口，遵守 UI 音效開關。 */
	UFUNCTION()
	void HandleHUDSelectionChanged();
	/** 清理 HUD 暫停層；只解除本選單取得的 World 暫停。 */
	void ClosePauseMenu();
	/** 暫停模態層憑證；只有有效頂層可以接收暫停按鈕回呼。 */
	FTndaUILayerHandle PauseLayer;
	/** 若開框前已因除錯暫停，關閉本選單不能解除該暫停。 */
	bool bPauseMenuOwnsWorldPause = false;
	/** 彈出本 Controller 的訊息層；堆疊移除畫面、恢復背景及回焦，不執行確認行為。 */
	void CloseSystemMessageBox();
	/** 結算層憑證；同一層存活時不因百分秒事件重新推入或改焦點。 */
	FTndaUILayerHandle ResultLayer;
	/** 正式整場身分；新 Match 清掉教學摘要留存的前場結果。 */
	int32 HUDMatch = 0;
	/** 按鈕轉送正式 Match Reset；受理後由 pending 快照立即收起操作，連按無副作用。 */
	UFUNCTION()
	void HandleRematchRequested();
	/** 推入／彈出結算層；輸入模式及回焦由堆疊處理，不清教師自行加入的忽略層。 */
	void SetResultUIActive(bool bActive);
	/** 統一解除 HUD 按鈕及資料來源訂閱，舊畫面回呼不能操作新比賽；不延長來源生命週期。 */
	void UnbindBattleHUD();
	/** 固定玩家生命值來源；重接及 EndPlay 解除訂閱，不延長元件生命週期。 */
	TWeakObjectPtr<UFightingHealthComponent> PlayerHealthSource;
	/** 固定 CPU 生命值來源；不因角色畫面左右改變而交換。 */
	TWeakObjectPtr<UFightingHealthComponent> CpuHealthSource;
	/** HUD 的正式回合來源；重接先移除舊來源事件，再綁定目前 GameMode。 */
	TWeakObjectPtr<AFightingGameMode> BattleHUDSource;
	/** 來源身分決定固定左右，舊來源事件不寫入新 HUD。 */
	UFUNCTION()
	void HandleHUDHealthChanged(UFightingHealthComponent* Source, int32 Current, int32 Maximum);
	/** 正式生命週期轉移時補接資料；不是逐幀輪詢。 */
	UFUNCTION()
	void HandleHUDRoundState(int32 Round, EFightingRoundState State);
	/** 轉交正式快照，新 Match 清前場教學結果；依終局／pending 切換輸入與焦點，不自行倒數。 */
	UFUNCTION()
	void HandleHUDStateChanged(FFightingHUDState Snapshot);
	/** 正式值快照事件，只更新展示副本；不由角色終態補造結果。 */
	UFUNCTION()
	void RetainRoundTeachingResult(FFightingRoundResult Result);

public:

	/** 目前 View Target 為有效格鬥攝影機時回傳 true。 */
	bool IsFightingCameraActive() const;

	/**
	 * 提供目前格鬥攝影機旋轉，供角色計算相對畫面的移動方向。
	 * 攝影機尚未啟用時回傳 false，且不修改 `OutRotation`。
	 */
	bool GetFightingCameraRotation(FRotator& OutRotation) const;
	/** 以目前生命值立即同步 HUD 血條（不播受擊殘影）；挑戰開場設定 HP 後由 GameMode 呼叫。HUD 尚未建立時不做事。 */
	void SyncBattleHUDHealth();

	/**
	 * 唯讀教學摘要與顯示狀態（Visible／Off／MultiWorld／GlobalMessagesOff／Unavailable；排除組態為 Unsupported）。
	 * 文字只觀察本 World 正式資料；Visible 表示允許提交，不能代替實際畫面驗收。
	 */
	UFUNCTION(BlueprintPure, Category="Fighting Debug|Round")
	FString GetRoundTeachingDebugText(FString& DisplayState) const;

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	/** 僅供獨立 Console 指令修改本 Controller 的顯示意圖，不影響既有 Debug 或時間控制。 */
	void SetRoundDebugEnabled(bool bEnabled);
#endif

#if !UE_BUILD_SHIPPING
	/**
	 * 除錯時間狀態的單行摘要，例如 `Time x1.0`、`Time x0.125 | PAUSED | Step 3`。
	 * 熱鍵回饋與 Combat Debug 1P 面板共用此格式；暫停與倍率讀 World，只有逐格計數由本 Controller 保存。
	 */
	FString GetDebugTimeText() const;

	/**
	 * 逐格的第二階段：在逐格那一幀重新暫停並還原 World 幀時間上下限；也負責在未暫停時把逐格計數歸零。
	 * 逐格按下後、那一幀開始前 World 又被暫停時，只還原設定並回報取消，不計格數。
	 * 放在 Tick 而非 PlayerTick：暫停中 APlayerController::TickActor 只呼叫 TickPlayerInput 與 Tick，不呼叫 PlayerTick。
	 */
	virtual void Tick(float DeltaTime) override;


private:
#if !UE_BUILD_TEST
	/** 暫停中的 Controller Tick 仍更新同一訊息；資料缺失時移除自己的 key。 */
	void UpdateRoundTeachingDebug();
	/** 正式 HUD 為預設畫面；摘要須手動開啟，沿用物件的 Reset 不改此意圖。 */
	bool bShowRoundDebug = false;
	/** 只清理本 Controller 曾提交的訊息，避免非寫入者清掉另一 World 的共用 key。 */
	bool bOwnsRoundTeachingMessage = false;
	/** 僅在顯示資格轉移時記錄原因，暫停更新不逐幀刷 Log。 */
	FString LastRoundTeachingDisplayState;
	/** 同一 GameMode 只訂閱一次；顯示關閉仍持續觀察，沿用 Controller 的 Reset 不重綁。 */
	void ObserveRoundTeachingResult();
	/** 訂閱來源限本 World；EndPlay 解除，不延長 GameMode 的生命週期。 */
	TWeakObjectPtr<AFightingGameMode> RoundTeachingSource;
	/** 唯一最近正式結果的值副本；跨 Reset 保留，EndPlay 清空。 */
	FFightingRoundResult LatestTeachingResult;
#endif
	/**
	 * Num .：暫停中前進剛好一個設計幀（1/60 遊戲秒），不受倍率與實際 FPS 影響；未暫停時只暫停不前進。
	 * 做法是把本 World Settings 的 Min／MaxUndilatedFrameTime 都暫設為 1/60 ÷ 倍率並解除暫停，讓下一幀的遊戲時間
	 * 被夾成剛好 1/60 並完整 Tick 一次，再由 Tick 重新暫停並還原。只影響本 World，不動引擎層級的 FApp 時間設定。
	 * 逐格尚未完成時再按會被忽略；GameMode 拒絕解除暫停時還原設定並寫 Warning。
	 */
	void StepDebugFrame();

	/**
	 * 右 Ctrl + F12：以 Player 0 目前 `bShowCombatDebug` 的相反值執行 `tnda.Debug.ShowCombatDebug on|off`，
	 * 不另存狀態。引擎組合鍵判定分不出左右 Ctrl，因此在 F12 按下時自行檢查右 Ctrl 按住且左 Ctrl 未按住；
	 * Player 0 不是 AFightingPlayerCharacter 時只寫 Warning。
	 */
	void ToggleCombatDebugHotkey();

	/**
	 * 右 Ctrl + F11：以 Player 0 目前 `bShowCameraDebug` 的相反值執行 `tnda.Debug.ShowCameraDebug on|off`，
	 * 左右 Ctrl 判定與失敗行為同 ToggleCombatDebugHotkey。
	 */
	void ToggleCameraDebugHotkey();

	/** 還原逐格前保存的 World 幀時間上下限並結束逐格；沒有進行中的逐格時不動作。 */
	void RestoreDebugStepTimeStep();

	/** 逐格已解除暫停、等待下一幀重新暫停期間為 true。 */
	bool bDebugStepInProgress = false;
	/** 開始逐格時的 GFrameCounter；Tick 看到更晚的幀才代表逐格那一幀已在 Tick。 */
	uint64 DebugStepStartFrame = 0;
	/** 本次暫停以來成功前進的格數；恢復執行時歸零。 */
	int32 DebugStepCount = 0;
	/** 逐格前 World Settings 的 Min／MaxUndilatedFrameTime；逐格那一幀結束後原樣還原。 */
	float SavedMinUndilatedFrameTime = 0.0f;
	float SavedMaxUndilatedFrameTime = 0.0f;

	/**
	 * Space 熱鍵：切換 World 暫停。沿用引擎暫停狀態，因此與 Console `pause` 互通；
	 * GameMode 不允許暫停時 SetPause 失敗，只回報目前狀態。
	 */
	void ToggleDebugPause();

	/** Num +／Num -：時間倍率往上／往下移一個檔位；實際移動見 StepDebugTimeScale。 */
	void IncreaseDebugTimeScale();
	void DecreaseDebugTimeScale();

	/**
	 * 在固定檔位 ×0.125～×4 之間移動 Direction（+1／-1）格，以 SetGlobalTimeDilation 寫回 World。
	 * 目前倍率不在檔位上（例如先下過 Console `slomo 0.3`）時，先以對數距離對齊最近檔位再移動；
	 * 到兩端時不改值，只重送回饋。暫停中也可調整，恢復後沿用。
	 */
	void StepDebugTimeScale(int32 Direction);

	/** 每次熱鍵動作寫一行 Display Log，並以固定 key 顯示約 2 秒畫面訊息（新訊息取代舊訊息）。 */
	void ReportDebugTime(const TCHAR* Action) const;
#endif

};
