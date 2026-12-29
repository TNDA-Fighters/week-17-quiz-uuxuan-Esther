// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FightingRoundTypes.h"
#include "FightingHUDState.h"
#include "FightingFeedbackSettings.h"
#include "GameFlow/TndaMatchTypes.h"
#include "FightingGameMode.generated.h"

class AFightingCameraActor;
class AFightingCpuCharacter;
class AFightingPlayerCharacter;
class APlayerStart;
class APlayerController;
class UAudioComponent;
class USoundBase;

/**
 * 一名本機玩家對一名 CPU 的開場與唯一回合管理入口。
 * 標準生成與 Possess 完成後仍須站穩擂台並經 READY；結果只接受成對幀末快照。
 * 中間回合結算 2.5 遊戲秒後沿用物件完整重設；第二勝保持整場終局，等待正式再戰。
 */
UCLASS(abstract)
class AFightingGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	/** 啟用遊戲時間流程 Tick，不在暫停期間累計倒數。 */
	AFightingGameMode();
	/** 本 World 套用的對戰模式；InitGame 決定後整個 World 不變，〈再來一局〉也沿用。直接開 stage1 為單人一般對戰。 */
	const FTndaMatchRequest& GetActiveMatch() const { return ActiveMatch; }
	/** 雙人對戰：2P 操作原本的 CPU 角色。 */
	bool IsVersusMatch() const { return ActiveMatch.bVersus; }
	/** 目前挑戰種類；一般對戰為 None。 */
	ETndaChallengeMode GetActiveChallenge() const { return ActiveMatch.Challenge; }
	/** 挑戰 3「限時血量戰」：HP 歸零回滿、出界判平手。命中結算與勝利姿勢判定都以此為準。 */
	bool IsTimedHpBattle() const { return ActiveMatch.Challenge == ETndaChallengeMode::TimedHpBattle; }
	/** 挑戰 2「把鐵壁逼出場」：CPU 不因拳腳扣血，只能靠出界取勝。 */
	bool IsIronWall() const { return ActiveMatch.Challenge == ETndaChallengeMode::IronWall; }
	/**
	 * 命中結算前決定實際扣血量：挑戰 2 且目標是本局 CPU 時回傳 0（並記 Log），其他情況原樣回傳。
	 * 只改扣血量，Hitstun／Blockstun 仍由 DamageTable 決定，所以受擊反應照常。
	 */
	int32 ResolveChallengeDamage(const AFightingCharacter* Target, int32 Damage) const;
	/** 本局每回合的有效時限：Class Defaults 的 RoundDurationSeconds，挑戰 1「倒數加倍」時減半，挑戰 3 改用 TimedHpRoundSeconds。遊戲速度不變。 */
	double GetEffectiveRoundDuration() const;
	/**
	 * 挑戰 3「限時血量戰」的計分：攻擊者一般命中（非格擋）對手時呼叫，累加本回合打中對方的傷害值。
	 * 只在挑戰 3、Fight 期間、攻擊者是本局 1P 或 CPU 時計入；對方 HP 已是 0 時照樣計入這一擊的傷害值。
	 */
	void RecordChallengeDamage(const AFightingCharacter* Attacker, int32 Damage);
	/** 本回合雙方累計打中對方的傷害（只有挑戰 3 會累加；每回合開始歸 0）。 */
	int32 GetPlayerDamageDealt() const { return PlayerDamageDealt; }
	int32 GetCpuDamageDealt() const { return CpuDamageDealt; }
	/** 限時血量戰：受擊方離開硬直後，從 0 補滿整條血所需秒數（固定速率）。 */
	float GetChallengeRefillSeconds() const { return ChallengeRefillSeconds; }
	/** 每次 ROUND 開始及整場結果通知 Blueprint 從共用 DA 選 BGM；只在同步回呼期間接受交回。 */
	UFUNCTION(BlueprintImplementableEvent, Category="Fighting Match|Feedback")
	void ReceiveBgmCue(EFightingBgmCue Cue, int32 MatchSerial);
	/** Blueprint 選材後交回原生音軌管理；Match 身分與時機不符時略過。 */
	UFUNCTION(BlueprintCallable, Category="Fighting Match|Feedback")
	void PlayBgmCue(EFightingBgmCue Cue, int32 MatchSerial, const FFightingBgmSelection& Selection);
	/** 執行中停用會淡出目前音樂；再次啟用只影響之後的 ROUND／整場結果時機。 */
	UFUNCTION(BlueprintCallable, Category="Fighting Match|Feedback")
	void SetBgmEnabled(bool bEnabled);
	/** GameMode Blueprint 與角色共用玩家 Blueprint 已指定的 DA；缺值由播放入口警告。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Feedback")
	UFightingFeedbackSettings* GetBgmSettings() const;
	/** 正式提示時機同步交給 Blueprint 從共用 DA 取播報素材。 */
	UFUNCTION(BlueprintImplementableEvent, Category="Fighting Match|Feedback")
	void ReceiveAnnouncementCue(EFightingAnnouncementCue Cue, int32 RoundSerial);
	/** 只接受當次正式提示同步回呼，舊交手選材不得補播。 */
	UFUNCTION(BlueprintCallable, Category="Fighting Match|Feedback")
	void PlayAnnouncementCue(EFightingAnnouncementCue Cue, int32 RoundSerial, const FFightingAnnouncementSelection& Selection);
	/** 執行期關閉時立即停止目前語音，只影響後續正式播報。 */
	UFUNCTION(BlueprintCallable, Category="Fighting Match|Feedback")
	void SetAnnouncementsEnabled(bool bEnabled);
	/** 供 GameMode Blueprint 從雙方共用的回饋 DA 挑選語音。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Feedback")
	UFightingFeedbackSettings* GetAnnouncementSettings() const;
	/** Controller 的 UI 音效沿用玩家與 CPU 共用的設定；未完成配對時回傳空。 */
	UFightingFeedbackSettings* GetFeedbackSettings() const;
	/** 唯讀回合階段；初始化失敗留在當前階段但關閉資格。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	EFightingRoundState GetRoundState() const { return RoundState; }
	/** 初始回合為 1；每次實際重設遞增一次。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	int32 GetRoundNumber() const { return RoundNumber; }
	/** 流程等待的剩餘遊戲秒；無計時或失敗回傳 -1，不是正式 Round Timer。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	float GetRoundWaitRemainingSeconds() const;
	/** 正式戰鬥倒數；資格失效或 Reset 已受理即不可用，不以 0 秒冒充未開始。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	FFightingRoundTimer GetRoundTimer() const;
	/** HUD 初次掛載與事件回呼共用快照；準備顯示完整時長，Reset 不冒充零秒。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|HUD")
	FFightingHUDState GetHUDState() const;
	/** 正式整場副本；唯一計分由 SubmitResolvedRound 完成，畫面不得自行加分。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match")
	FFightingMatchState GetMatchState() const { return MatchState; }
	/** Debug 與 PrintFighters 共用小數倒數及獨立流程等待；不可用以 n/a 表示。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	FString GetRoundDebugText() const;
	/** 唯讀重驗雙向配對、Possess 與 View Target；教學情境不得以存在角色取代正式必要條件。 */
	bool HasValidRoundParticipants() const;
	/** 結果副本；bValid 為 false 表示本回合尚未結束。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	FFightingRoundResult GetRoundResult() const { return RoundResult; }
	/** 最近已結算回合的不可變副本；Round Reset 保留，新 Match 清空。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	FFightingRoundResult GetLatestRoundResult() const { return LatestRoundResult; }
	/** 所有正式戰鬥入口的共同前提；失敗、未配對或非 Fight 一律拒絕。 */
	bool IsRoundFight() const { return !bStartupFailed && !bResetRequested && !bResetInProgress && RoundState == EFightingRoundState::Fight; }
	/** 未終局才受理，保留比分與顯示號；時間廣播內先排隊，其餘立即封住行動，下一 Tick 清理。 */
	UFUNCTION(BlueprintCallable, Category="Fighting Match|Round")
	bool RequestRoundReset();
	/** 只從整場終局受理；下一 Tick 清分、建立新 Match 身分並完整 Reset，重複請求回傳 false。 */
	UFUNCTION(BlueprintCallable, Category="Fighting Match")
	bool RequestMatchReset();
	/** 已正式受理且尚待流程 Tick 執行；暫停中亦可讀，不推導手動／自動原因。 */
	UFUNCTION(BlueprintPure, Category="Fighting Match|Round")
	bool IsRoundResetPending() const { return bResetRequested; }
	/**
	 * 成對幀末套用雙方擊倒後呼叫；重驗回合身分及配對，重複或過期提交無副作用。
	 * 不接收勝方或可寫結果；資料只由本局雙方的正式終態與血量取得。
	 * 唯一定案先更新勝場與整場資料再發布；第二勝取消自動再戰並通知一次 OnMatchFinished。
	 */
	bool SubmitResolvedRound(int32 ExpectedRound, AFightingCharacter* PairMember);
	/** 純規則：KO／RingOut 先於到期；無落敗而到期才比較 HP。剩餘秒數只保存，不反推到期。 */
	static FFightingRoundResult ResolveRoundResult(int32 Round, EFightingKnockOutCause PlayerCause,
		EFightingKnockOutCause CpuCause, int32 PlayerHealth, int32 CpuHealth,
		bool bTimeExpired = false, double RemainingSeconds = 0.0);
	/**
	 * 純規則：依挑戰種類調整已算出的回合結果。限時血量戰把單方／雙方出界改為平手（Winner=None、bDraw=true），
	 * 原因與兩側成因保留 RingOut 供 Log 判讀；時間到改以雙方累計傷害比較（多者勝、敗方成因 TimeOver，相同平手）。
	 * KO 與 None 模式原樣回傳。
	 */
	static FFightingRoundResult ApplyChallengeToRoundResult(const FFightingRoundResult& Result, ETndaChallengeMode Challenge,
		int32 PlayerDamage = 0, int32 CpuDamage = 0);
	/** 純規則（crisis-bgm）：生命值上限大於 0 且目前生命值 ≤ 上限 × Ratio 時應播危機音樂。 */
	static bool ShouldPlayCrisisBgm(int32 CurrentHealth, int32 MaxHealth, float Ratio);
#if !UE_BUILD_SHIPPING
	/** 開發情境只縮短同一有效 Fight 的期限，允許 0 供同幀競合；無效值、跨局或延長要求失敗且不改輸出。成功保存原期限供取消還原，不暴露 Blueprint 寫入入口。 */
	bool SetScenarioRoundTime(int32 ExpectedRound, double RemainingSeconds, double& PreviousDeadline);
	/** 只還原同一未結算 Fight；跨回合、pending 或已凍結結果不回寫。 */
	void RestoreScenarioRoundTime(int32 ExpectedRound, double PreviousDeadline);
#endif

	/** 一次轉移通知；Round 編號供後續 UI 辨識生命週期，不修改角色狀態。 */
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FRoundStateChanged, int32, Round, EFightingRoundState, State);
	/** 結果只發布一次值快照，觀察者不能改寫 GameMode 保存的結果。 */
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FRoundResultPublished, FFightingRoundResult, Result);
	/** 回合階段的唯一對外事件。 */
	UPROPERTY(BlueprintAssignable, Category="Fighting Match|Round")
	FRoundStateChanged OnRoundStateChanged;
	/** 幀末定案的唯一對外事件。 */
	UPROPERTY(BlueprintAssignable, Category="Fighting Match|Round")
	FRoundResultPublished OnRoundResult;
	/** 開戰、整秒變化、凍結及不可用轉移；跨秒只送目前值，訂閱者可先讀 Getter。 */
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FRoundTimerChanged, FFightingRoundTimer, Timer);
	UPROPERTY(BlueprintAssignable, Category="Fighting Match|Round")
	FRoundTimerChanged OnRoundTimerChanged;
	/** 與整秒事件共用原子派發；遊戲幀只送目前百分秒及提示，不補播歷史值。 */
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHUDStateChanged, FFightingHUDState, Snapshot);
	UPROPERTY(BlueprintAssignable, Category="Fighting Match|HUD")
	FHUDStateChanged OnHUDStateChanged;
	/** 第二勝定案只發布一次完整整場副本；不受勝敗動畫長度影響。 */
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMatchFinished, FFightingMatchState, Result);
	UPROPERTY(BlueprintAssignable, Category="Fighting Match")
	FMatchFinished OnMatchFinished;

protected:
	/** Class Defaults 的每回合遊戲秒數；開戰時須有限且大於 0，Fight 期間修改不重算期限。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting Match|Round")
	double RoundDurationSeconds = 60.0;
	/** Preparing 超時及 READY 邊界使用 World 時間；必要物件失效立即停止流程。 */
	virtual void Tick(float DeltaSeconds) override;
	/** 比任何玩家登入與 CPU 生成都早：從 GameFlow 讀取一次本場對戰模式並記 Log，後續生成與規則都以此為準。 */
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	/** 世界開始遊戲時為本機 GameViewport 明確啟用 FPS 統計；無畫面輸出的執行環境安全略過。 */
	virtual void BeginPlay() override;
	/** 離開對戰 World 時停止兩條淡化音軌，不保留舊 Match 的音訊。 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 固定選用 PlayerStart Tag；忽略 URL 具名入口與 StartSpot 快取，兩種出生點均須唯一。 */
	virtual AActor* FindPlayerStart_Implementation(AController* Player, const FString& IncomingName) override;

	/** 只對已由 GameFlow 首錯接管的出生點登入失敗保留 Controller，供確認退出；不補生成位置或 Pawn。 */
	virtual bool UpdatePlayerStartSpot(AController* Player, const FString& Portal, FString& OutErrorMessage) override;

	/** PIE 可能在找不到出生點後改走原點備援；設定已失敗時阻止該路徑生成玩家，其餘沿用父類。 */
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform) override;

	/** 標準玩家初始化後完成 CPU、配對、朝向、相機及 View Target，最後通知 AI；任一步失敗不交出控制。 */
	virtual void FinishRestartPlayer(AController* NewPlayer, const FRotator& StartRotation) override;
	/** 必要資源未就緒時延後標準 RestartPlayer；設定失敗不排新工作，直接 stage1 PIE 與正式進場走相同驗證。 */
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;

	/** GameMode Blueprint 的 CPU 類別；必須為有效、非抽象的 FightingCpuCharacter 子類，否則停止開場。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting Match")
	TSubclassOf<AFightingCpuCharacter> CpuClass;

	/** 可選的格鬥攝影機 Blueprint 子類；未指定時使用原生相機，構圖參數留在相機類別。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting Match")
	TSubclassOf<AFightingCameraActor> FightingCameraClass;
	/** 只停用整場音樂，不改正式 Fight、計分與重設。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Fighting Match|Feedback")
	bool bEnableBgm = true;
	/** 關閉播報不影響正式回合時程或結果。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Fighting Match|Feedback")
	bool bEnableAnnouncements = true;

private:
	/** 兩種重設共用受理／清理護欄；時間事件內只排意圖，整批發布後才封住行動。 */
	bool RequestReset(bool bNewMatch);
	/** 已受理的整場重設意圖；僅 ResetRound 消費，不提早改寫已發布結果。 */
	bool bMatchResetRequested = false;
	/** 時間事件內排隊的重設種類，與 bQueuedTimerReset 同批清除。 */
	bool bQueuedMatchReset = false;
	/** 唯一比分與整場狀態；正式回合定案先更新，再發任何展示事件。 */
	FFightingMatchState MatchState;
	/** 自動勝利銜接才推進顯示號；手動重打與 Draw 不使用此意圖。 */
	bool bAdvanceDisplayRound = false;
	/** 沿用既有物件與長期訂閱；先還原情境，再失效化播放、恢復開場及相機。 */
	void ResetRound();
	/** 首次碰撞調整完成後的站位；不讀可能於執行期更動的 PlayerStart。 */
	FTransform PlayerOpeningTransform;
	FTransform CpuOpeningTransform;
	/** 同一清理批次只接受一次請求；結果或狀態事件中的重入亦拒絕。 */
	bool bResetRequested = false;
	bool bResetInProgress = false;
	/** 唯一階段轉移、Log 與事件；先改資格再讓 CPU 仲裁，不改 AI 意圖。 */
	void SetRoundState(EFightingRoundState State);
	/** 正式選材交給跨 World 持有者交叉淡化；缺素材不切掉舊音樂。 */
	void TransitionBgm(const FFightingBgmSelection& Selection, FName AssetName);
	/** 正式時機只發一次同步 Blueprint 選材事件，不允許舊回呼補播。 */
	void PublishBgmCue(EFightingBgmCue Cue);
	/** 每幀在 Fight 期間檢查 1P 生命值，跨過 CrisisHealthRatio 時在 Stage 與 Crisis 之間切換（crisis-bgm）。 */
	void UpdateCrisisBgm();
	/** 目前是否已切到危機音樂；發布 Stage／Win／Lose 時清除。 */
	bool bCrisisBgmActive = false;
	/** 整場重設時淡出目前勝敗音樂，下一場 ROUND 開始時新建場地音軌。 */
	void FadeOutBgm();
	/** 只依當前正式開場提示或唯一結果發布一次語音。 */
	void PublishAnnouncementCue(EFightingAnnouncementCue Cue);
	/** 新語音取代前一語音；Reset 與 World 結束直接停止。 */
	void StopAnnouncement();
	/** 目前播放中的 2D 語音；弱參照不延長 AudioComponent 壽命。 */
	TWeakObjectPtr<UAudioComponent> CurrentAnnouncement;
	/** 各用途缺素材只記錄一次警告，避免每回合重複洗版。 */
	TSet<EFightingAnnouncementCue> MissingAnnouncementWarnings;
	/** 只在同步 Blueprint 選材事件期間接受回呼。 */
	bool bAnnouncementSelectionPending = false;
	/** 本次選材所屬回合，用於拒絕舊事件。 */
	int32 PendingAnnouncementRound = 0;
	/** 本次等待的播報用途，用於拒絕不相符的回呼。 */
	EFightingAnnouncementCue PendingAnnouncementCue = EFightingAnnouncementCue::Round1;
	/** 大幀可跳過 READY 文字，不能補播過期語音。 */
	bool bReadyAnnouncementSent = false;
	/** 缺素材警告按素材名稱去重，避免每次結果重入洗版。 */
	TSet<FName> MissingBgmWarnings;
	/** 僅在 ReceiveBgmCue 同步呼叫中允許一次 PlayBgmCue。 */
	bool bBgmSelectionPending = false;
	/** 本次通知對應的正式 Match，避免重設後的舊選材回呼。 */
	int32 PendingBgmMatch = 0;
	/** 本次通知的 stage／win／lose 種類，防止 Blueprint 交回其他用途音樂。 */
	EFightingBgmCue PendingBgmCue = EFightingBgmCue::Stage;
	/** 初始角色與相機沿用標準開場生成；只讀取它們形成正式回合快照。 */
	UPROPERTY(Transient)
	TObjectPtr<AFightingPlayerCharacter> RoundPlayer;
	/** 共用相機實體，供準備資格檢查。 */
	UPROPERTY(Transient)
	TObjectPtr<AFightingCameraActor> RoundCamera;
	/** 唯一回合階段，建立時即限制 Spawn 期間的戰鬥入口。 */
	EFightingRoundState RoundState = EFightingRoundState::Preparing;
	/** 初始編號；只由正式回合管理遞增。 */
	int32 RoundNumber = 1;
	/** 本回合定案值，禁止重複提交改寫。 */
	FFightingRoundResult RoundResult;
	/** 與當局結果分開，供重設後初次掛載的顯示端讀取。 */
	FFightingRoundResult LatestRoundResult;
	/** 整秒與 HUD 值各自去重，共同保護事件重入；不能半途受理 Reset。 */
	void PublishRoundTimer();
	/** 上次展示值；獨立於保留給既有消費者的整秒快照。 */
	FFightingHUDState PublishedHUDState;
	/** 首次快照必須通知，即使剛好等於預設欄位值。 */
	bool bHasPublishedHUDState = false;
	/** 合法站穩後的開場起點；Reset 清除，跨門檻大幀不延長提示。 */
	double IntroStartedAt = -1.0;
	/** 上次已通知的時間快照；在廣播前保存，重入不得重播舊值。 */
	FFightingRoundTimer PublishedTimer;
	bool bHasPublishedTimer = false;
	/** 同一通知的觀察者須看到相同正式快照；期間的 Reset 先排隊，廣播結束於同幀受理。 */
	bool bPublishingTimer = false;
	/** 時間事件內至多排入一次 Reset，不讓後面的訂閱者讀到半途變更的狀態。 */
	bool bQueuedTimerReset = false;
	/** 遊戲時間期限；-1 表示沒有等待。 */
	double RoundDeadline = -1.0;
	/** 只由正式 Fight 起算的絕對遊戲時間期限，Reset 清除；與流程等待分開。 */
	double FightDeadline = -1.0;
	/** 開場控制與相機已完成後才驗證存活；此前交給既有生成錯誤政策。 */
	bool bRoundInitialized = false;
	/** 正式切圖仍在黑幕下時，不讓世界時間推進 ROUND／READY。 */
	bool bOpeningHeldForTravel = false;
	/** 等待非同步必要資源的本機玩家；完成後只提交一次標準生成流程。 */
	TWeakObjectPtr<APlayerController> PendingStartingPlayer;
	/** 只接受關卡內指定 PlayerStartTag 的唯一出生點；排除 PlayerStartPIE，錯誤交由 ReportStartupError 回報。 */
	APlayerStart* FindSpawnPoint(FName StartTag);

	/** 每次世界生命週期只回報一次設定錯誤，停止後續生成並交 GameFlow 模態確認退出；無管理者才用 Editor 備援。 */
	void ReportStartupError(const FString& Message);

	/** 本次開場建立的 CPU；保留參照可避免重複進入初始化時生成第二名對手。 */
	UPROPERTY(Transient)
	TObjectPtr<AFightingCpuCharacter> CpuCharacter;

	/** 設定失敗後禁止接續生成，也避免 Unreal 重試玩家出生時反覆彈窗。 */
	bool bStartupFailed = false;
	/** InitGame 讀到的對戰模式；只在 InitGame 寫入一次。 */
	FTndaMatchRequest ActiveMatch;
	/** 挑戰 2：關閉並隱藏本 World 的場地邊界牆（Tag ArenaBoundary），讓角色能被逼出擂台；其他模式不做任何事。 */
	void RemoveArenaBoundaryForChallenge();
	/** 挑戰 1「半血開局」：雙方生命值重設後把 1P 的 HP 設為 CPU 上限的一半；其他模式不做任何事。 */
	void ApplyChallengeStartingHealth();
	/** 限時血量戰的回滿時間（秒）；可在 BP_FightingGameMode Class Defaults 調整手感，預設 1 秒。 */
	UPROPERTY(EditDefaultsOnly, Category = "Challenge", meta = (ClampMin = "0.1", Units = "s"))
	float ChallengeRefillSeconds = 1.0f;
	/** 1P 生命值 ≤ 上限 × 此比例時切成危機音樂（crisis-bgm）；可在 BP_FightingGameMode Class Defaults 調整，預設 20%。 */
	UPROPERTY(EditDefaultsOnly, Category = "Fighting Match|Feedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CrisisHealthRatio = 0.2f;
	/** 挑戰 3「限時血量戰」每回合的時限（秒）；可在 BP_FightingGameMode Class Defaults 調整，預設 30 秒。 */
	UPROPERTY(EditDefaultsOnly, Category = "Challenge", meta = (ClampMin = "1.0", Units = "s"))
	double TimedHpRoundSeconds = 30.0;
	/** 挑戰 3：本回合 1P 打中對方的累計傷害。 */
	int32 PlayerDamageDealt = 0;
	/** 挑戰 3：本回合 CPU（雙人模式為 2P）打中對方的累計傷害。 */
	int32 CpuDamageDealt = 0;
	/** 回合開始時把雙方累計傷害歸 0。 */
	void ResetChallengeDamageScores();
};
