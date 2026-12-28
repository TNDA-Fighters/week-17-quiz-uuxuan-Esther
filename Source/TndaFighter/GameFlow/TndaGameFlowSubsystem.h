// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "UI/TndaUILayerStack.h"
#include "TndaMatchTypes.h"
#include "TndaGameFlowSubsystem.generated.h"

class SWidget;
class UAudioComponent;
class USoundBase;
class UGameViewportClient;
class USystemMessageBox;
class UUserWidget;
class FGameFlowLoadErrors;
struct FStreamableHandle;
struct FWorldContext;

/** 必要資源的單次準備狀態；只有 Ready 可以生成或揭幕對戰。 */
enum class ETndaCombatPreparationState : uint8
{
	Idle,
	LoadingTables,
	LoadingMontages,
	Ready,
	Failed
};

/** Week 17 的跨 World 黑幕與戰鬥資源持有者；GameInstance 生命週期跨越 entry、loading 與 stage1。 */
UCLASS()
class UTndaGameFlowSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** 建立主選單曲的 cook 引用；不載入戰鬥回饋設定。 */
	UTndaGameFlowSubsystem();
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	/** 主選單的唯一開始入口；先建立跨 World 遮罩，再進入真正的 loading 關卡。重複請求安全拒絕。
	 *  Request 為這次選擇的對戰模式（單人／雙人／挑戰），請求成立才保存，跟著請求跨過兩次切圖。 */
	bool BeginMatchFromEntry(UWorld* EntryWorld, const FTndaMatchRequest& Request = FTndaMatchRequest());
	/** loading World 開始非同步準備；完成後由其 GameMode 轉往 stage1。 */
	void BeginLoadingPreparation(UWorld* LoadingWorld);
	/** 只在 loading World 開始切向 stage1 前接受取消。 */
	bool CanCancelLoading() const;
	bool CancelLoadingFromUI();
	/** 準備／初始化失敗先撤銷工作，再顯示一次共用訊息框；確認後正常退出，PIE 保留 Editor。 */
	void ShowPreparationFailure(UWorld* World, const FString& Reason);
	bool IsFailurePresented() const { return bFailurePresented; }
	const FString& GetPreparationFailureReason() const { return PreparationFailureReason; }
	/** 只供正式載入邊界的受控 stage1 初始化失敗案例。 */
	bool ShouldInjectStageStartupFailure(bool bAfterReveal = false);
	/** 必要資源已全部驗證後才開始第二次真實 World 切換。 */
	bool StartPreparedStageTravel(UWorld* LoadingWorld);
	/** 教師直接開 stage1 時沿用同一必要資源準備，並先遮住尚未生成的場景。 */
	void BeginDirectStagePreparation(UWorld* StageWorld);
	/** 正常取消／離場共同清理；可選擇回到 entry，避免過期非同步回呼接續舊請求。 */
	void AbortPreparation(UWorld* World, bool bReturnToEntry);
	/** 戰鬥資源的共同釋放入口，供後續離場流程沿用。 */
	void ReleaseCombatResources();
	/** 查跨圖起播的場地音軌，供載入交接紀錄；ROUND 開始仍明確要求重新起播。 */
	bool HasActiveStageMusic() const;
	/** 跨關卡音軌只由 GameInstance 持有；同曲保持播放位置。 */
	void TransitionMusic(USoundBase* Sound, float Volume, float FadeSeconds, FName Role, bool bRestartSame = false);
	/** 整場再戰淡出勝敗曲，下一場 ROUND 開始時再起播場地曲。 */
	void FadeOutMusic(float FadeSeconds);
	/** entry 建立時不重播已在返回路徑起播的主題曲。 */
	void PlayEntryMusic(bool bRestart = false);
	/** 選單操作受理後播放獨立短音；回傳秒數供離開遊戲等待聲音播畢。 */
	float PlayMenuClick();
	/** 共用選項切換短音；UI 音訊在 World 暫停時仍能播放。 */
	UAudioComponent* PlayMenuItemChange();
	/** 只表示來自 entry 的正式請求；直接 stage1 PIE 沒有此身分。 */
	bool IsMatchRequestActive() const { return bMatchRequestActive; }
	/** 本次主選單請求的對戰模式；沒有成立中的請求（直接開 stage1、已取消或失敗）一律回傳預設的單人一般對戰。 */
	FTndaMatchRequest GetRequestedMatch() const { return bMatchRequestActive ? RequestedMatch : FTndaMatchRequest(); }
	/** Loading GameMode 與戰鬥 GameMode 只依 Ready／Failed 推進，不繞過必要資源檢查。 */
	ETndaCombatPreparationState GetCombatPreparationState() const { return PreparationState; }
	bool IsStageTravelPending() const { return bStageTravelPending; }
	/** 當批成功數／直接請求總數；滿格只代表載入完成，仍須資料驗證與揭幕閘門。 */
	float GetLoadingPhaseProgress() const;
	/** 條下的批次計數、整數下限百分比與最新資源短名；下一批／清理時重設。 */
	FText GetLoadingProgressText() const;
	bool HasStartedViewportHandoff() const { return bViewportHandoffStarted; }
	void BeginViewportHandoff();
	bool HasDrawnPreparedWorld() const { return PreparedWorldDraws >= 2; }
	void RevealStage();

private:
	/** 所屬 GameInstance 直接載入 stage1 前也收集 import 首錯；不影響其他 World。 */
	void HandlePreLoadMap(const FWorldContext& Context, const FString& MapName);
	void HandlePostLoadMap(UWorld* World);
	void HandleViewportDrawn();
	/** 在原 World 建立不透明遮罩；沒有 GameViewport 時回傳 false，Headless PIE 仍可單獨備妥資料；WBP 損壞則提示失敗並遮黑。 */
	bool StartLoadingPresentation(UWorld* World);
	/** 真實 OpenLevel 前安裝同一 WBP 的 GPU 快照；失敗提示後回傳 false，呼叫者不得切圖。loading 抵達後停片，stage1 維持到對戰就緒。 */
	bool SetupMoviePlayer();
	/** 正式 loading 起播場地音樂；直接 stage1 PIE 不呼叫，待 ROUND 開始選曲。 */
	void StartStageMusic();
	/** GameInstance 結束或不返回選單時立即停止兩條跨圖音軌。 */
	void StopMusic();
	/** 音軌播畢或淡出後解除舊音源引用，不影響較新的音軌。 */
	void HandleMusicFinished(UAudioComponent* Audio);
	/** 第一段預取表格、雙方角色類別、表現設定與固定場地 BGM；正式選單請求另預取固定場地。 */
	void StartCombatPreparation();
	/** 同批資源並行請求；先固定去重清單並保留各 Handle，逐項成功後才接整批驗證。 */
	void LoadPreparationAssets(const TArray<FSoftObjectPath>& Paths, TFunction<void()> OnCompleted);
	/** 比對序號／階段／索引，檢查 Handle 及已設定硬相依來源；失敗不計數並立即失效。 */
	void HandlePreparationAssetLoaded(int32 Serial, ETndaCombatPreparationState State, int32 Index, bool bDelayElapsed);
	/** 逐項完成時計算型別是否符合當批用途；完整路徑同時符合多個登記時須全部通過，不符合回傳 false，由呼叫端統一提示失敗。Command 使用前仍須重驗 RowStruct，避免同次 PIE Reimport 改變資料。 */
	bool IsPreparationAssetTypeValid(const FSoftObjectPath& Path, UObject* Asset, ETndaCombatPreparationState State) const;
	/** 以 AssetRegistry 的已設定硬相依查核 package 來源；不把合法空白欄位當成缺失引用。 */
	bool ValidateAssetDependencies(const FSoftObjectPath& Path, FString& Reason);
	/** 資源批次重置計數及名稱；Ready 保留最後批次結果。 */
	void BeginLoadingPhase(ETndaCombatPreparationState State);
	/** 前兩個資源階段跑滿後各保留 0.3 真實秒、完成階段保留 0.5 真實秒；取消時撤銷等待。 */
	void CompleteLoadingPhase(TFunction<void()> OnCompleted);
	/** 只接受同一序號與 LoadingTables 狀態；收集 Command 指定的必要 Montage。 */
	void HandleTableAssetsLoaded(int32 ExpectedSerial, bool bDelayElapsed);
	/** 必要動畫到齊才建立 Reader 並執行資料驗證；任何缺失不得發布 Ready。 */
	void HandleMontageAssetsLoaded(int32 ExpectedSerial);
	/** 失敗保持 Failed，交共同提示後退出入口；立即使請求失效並清理資料快取。 */
	void FailCombatPreparation(const TCHAR* Reason);
	/** 資源失敗含完整來源；第一次失敗立即撤銷請求，舊回呼不能開第二個框。 */
	void FailPreparationAsset(const FSoftObjectPath& Path, const FString& Reason);
	/** 獨立致命 WBP 非同步建立成功後以致命層取代既有操作；失敗改走原生提示，不需要戰鬥 Controller 或聲光設定。 */
	void PresentFailureMessage();
	/** 只接受仍在頂層的致命憑證所屬訊息確認，正常清理後退出；不回選單、不執行重試。 */
	UFUNCTION()
	void HandleFailureConfirmed(USystemMessageBox* Source);
	/** 最多一次正常退出；PIE 僅要求結束遊戲，清理後仍保持 Failed 防止重啟。 */
	void QuitAfterFailure();
	/** 先彈出致命層，再移除自有畫面與取消載入 Handle，供取消／離場／GameInstance 結束共同清理。 */
	void RemoveFailureMessage();
	/** 停止驗證用跨圖錄音；即使 World 已清理也須關閉錄音。 */
	void StopPrototypeAudioCapture();
	/** 完成驗證用返回轉場錄音，ticker 只執行一次。 */
	bool FinishReturnAudioCapture(float DeltaSeconds);
	void RemoveLoadingOverlay();
	/** 即時版由 SObjectWidget 保活，靜態版只留下 GPU 貼圖；建立失敗回傳空指標。 */
	TSharedPtr<SWidget> MakeLoadingWidget(const FText& StageText, bool bInteractive = false);

	/** 切圖前診斷與切圖後遮幕交接；GameInstance 結束對稱解除。 */
	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle ViewportDrawnHandle;
	TWeakObjectPtr<UGameViewportClient> Viewport;
	TSharedPtr<SWidget> ViewportOverlay;
	/** 入口 UI 的硬 Cook 引用；只持有類別，不持有 instance 或舊 World。 */
	UPROPERTY()
	TSubclassOf<UUserWidget> LoadingWidgetClass;
	/** 所有已發出資源 Handle 保留至離場；當批索引只供計數，不讓下一批提早釋放第一批。 */
	TArray<TSharedPtr<FStreamableHandle>> PreparationLoadHandles;
	/** 準備及切圖期間的引擎 import 診斷，跨執行緒收集、GameThread 受理首錯。 */
	TSharedPtr<FGameFlowLoadErrors> LoadErrors;
	FTSTicker::FDelegateHandle LoadErrorTicker;
	/** 當批固定分母、完成索引與最新名稱；成功物件仍由全程 Handle 保護。 */
	TArray<TSharedPtr<FStreamableHandle>> PhaseLoadHandles;
	TArray<FSoftObjectPath> LoadingPhasePaths;
	/** 僅收錄通過驗證且完成交付的當批索引；同時防止重複回呼，Num() 即成功數。新批次／清理時清空，Ready 保留。 */
	TSet<int32> CompletedLoadingAssets;
	TFunction<void()> LoadingAssetsCompleted;
	TArray<FTSTicker::FDelegateHandle> DelayedAssetCompletionHandles;
	FString LastLoadedAssetName;
	/** UI 本身走獨立非同步請求；失敗只能轉原生對話框，不遞迴重試。軟類別提供 Cook 引用。 */
	UPROPERTY()
	TSoftClassPtr<USystemMessageBox> FailureMessageClass;
	UPROPERTY(Transient)
	TObjectPtr<USystemMessageBox> FailureMessage;
	/** 只借用顯示致命框時的本機玩家堆疊；清理不依賴可能已更換的 World／Controller。 */
	TWeakObjectPtr<UTndaUILayerStack> FailureLayerStack;
	/** 致命訊息的操作資格；清空後其他 owner 舊憑證失效，本憑證彈出後拒絕舊確認。 */
	FTndaUILayerHandle FailureLayer;
	TSharedPtr<FStreamableHandle> FailureMessageLoadHandle;
	bool bFailureQuitRequested = false;
	bool bFailureMessagePending = false;
	FTSTicker::FDelegateHandle DelayedTableCompletionHandle;
	FTSTicker::FDelegateHandle LoadingPhaseCompletionHandle;
	/** 第二段必須載入成功的 Montage 路徑；回呼只檢查同一請求的清單。 */
	TArray<FSoftObjectPath> RequiredMontagePaths;
	TWeakObjectPtr<UWorld> ActiveLoadingWorld;
	/** 正在播放的跨圖音軌；不持有舊 World。 */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> CurrentMusic;
	/** 前一音軌只保留到一真實秒淡出完成。 */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> OutgoingMusic;
	/** 防止 loading 切 stage1 或首次 FIGHT 重播同一曲。 */
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> CurrentMusicSound;
	/** 原生類別預設值提供明確 cook 引用，entry 不需載入戰鬥回饋設定。 */
	UPROPERTY()
	TObjectPtr<USoundBase> EntryMusicAsset;
	/** 固定場地曲的軟 Cook 引用；僅在準備批次載入，DA 留空也不會讓 Cook 漏收固定曲目。 */
	UPROPERTY()
	TSoftObjectPtr<USoundBase> StageMusicAsset;
	/** 明確 cook 引用，不需要選單載入戰鬥回饋設定。 */
	UPROPERTY()
	TObjectPtr<USoundBase> MenuItemChangeAsset;
	/** 標記音軌用途，供跨圖場地接續判斷。 */
	FName CurrentMusicRole;
	FTimerHandle PrototypeAudioCaptureTimer;
	/** 驗證用返回錄音跨 World 等待，不依賴 World Timer。 */
	FTSTicker::FDelegateHandle ReturnAudioCaptureHandle;
	double LoadingPhaseFullAt = 0.0;
	bool bLoadingPhasesComplete = false;
	int32 PreparedWorldDraws = 0;
	/** 每次開始與清理皆遞增；舊非同步完成回呼不得接續新請求。 */
	int32 PreparationSerial = 0;
	FString PreparationFailureReason;
	/** 必要資源只有 Ready 才能生成正式對局；Failed 必須由共用清理入口重置。 */
	ETndaCombatPreparationState PreparationState = ETndaCombatPreparationState::Idle;
	/** 跨 World 的遮罩與請求身分分開追蹤，直接 stage1 PIE 只有遮罩、沒有選單請求。 */
	bool bLoadingPresentationActive = false;
	bool bMatchRequestActive = false;
	/** 與 bMatchRequestActive 同生同滅：請求成立時寫入，取消、失敗與 Deinitialize 時清回預設，避免下一場殘留特殊規則。 */
	FTndaMatchRequest RequestedMatch;
	bool bFailurePresented = false;
	/** 有遮罩待揭幕；直接 PIE 也會設此旗標，但不代表已跨圖起播音樂。 */
	bool bStageTravelPending = false;
	bool bViewportHandoffStarted = false;
	bool bPrototypeAudioCaptureActive = false;
	/** 防止同一返回流程重複啟動錄音。 */
	bool bReturnAudioCaptureActive = false;
};
