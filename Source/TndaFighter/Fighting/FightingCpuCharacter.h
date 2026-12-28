// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FightingCharacter.h"
#include "Animation/AnimMontage.h"
#include "Engine/TimerHandle.h"
#include "FightingCpuCharacter.generated.h"

/** 預留給 StateTree：CPU 攻擊動畫播放完畢時通知等待中的任務。 */
DECLARE_DELEGATE(FOnEnemyAttackCompleted);

/** 預留給 StateTree：CPU 從空中落地時通知等待中的任務。 */
DECLARE_DELEGATE(FOnEnemyLanded);

/** CPU 死亡時供 Blueprint 與其他執行期系統訂閱的多播事件型別。 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnEnemyDied);

/** CPU 的相對 1P 測試移動模式；啟用時暫時獨占正式 AI 的移動控制。 */
UENUM(BlueprintType)
enum class EFightingCpuTestMovementMode : uint8
{
	/** 不提供測試移動輸入，依 Controller 保存意圖恢復正式 AI。 */
	Disabled UMETA(DisplayName = "關閉測試流程"),

	/** 以 CPU 原本最高移速的 25% 向 1P 靠近。 */
	ApproachPlayerSlow UMETA(DisplayName = "往 1P 方向靠近（慢）"),

	/** 以 CPU 原本最高移速向 1P 靠近。 */
	ApproachPlayerFast UMETA(DisplayName = "往 1P 方向靠近（快）"),

	/** 以 CPU 原本最高移速的 25% 遠離 1P。 */
	RetreatFromPlayerSlow UMETA(DisplayName = "往 1P 方向遠離（慢）"),

	/** 以 CPU 原本最高移速遠離 1P。 */
	RetreatFromPlayerFast UMETA(DisplayName = "往 1P 方向遠離（快）")
};

/** 除錯用的 CPU 防禦覆寫；介面在所有組態存在（packaged acceptance 與 Blueprint 可呼叫），只有 Console 入口限非 Shipping。
 * 由角色正式介面持有，隨角色與 World 一起消失。 */
UENUM(BlueprintType)
enum class EFightingCpuDefenseOverride : uint8
{
	/** 交還 StateTree：正式 AI 抽選並依 Defending 階段回報 CpuAI。 */
	Auto,
	/** `CPUDefense on`：可待機時固定 Defending，命中來源 CpuForced；正式 AI 不抽選。 */
	Forced,
	/** `CPUDefense off`：永不防禦、意圖 None；正式 AI 不抽選。 */
	Disabled
};

/** 正式 CPU 對單一 1P 攻擊序列的防禦決策生命週期。 */
UENUM(BlueprintType)
enum class EFightingCpuDefensePhase : uint8
{
	/** 沒有進行中的正式防禦週期。 */
	None,
	/** 已抽中並等待反應時間；此時命中仍正常受傷。 */
	Preparing,
	/** 反應時間完成且同一攻擊序列仍存活，可產生 CpuAI 防禦命中。 */
	Defending,
	/** 原序列已結束或準備中受擊，等待序列與反應完整收尾。 */
	Finishing,
	/** 防禦週期已收尾，等待 StateTree 進入並初始化既有 Wait Task。 */
	WaitPending
};

/**
 * CPU 對手的原生角色基底。
 *
 * 正式 Blueprint 自動建立 Controller；GameMode 完成定位後才交出 AI 控制。
 * 角色仲裁測試移動與正式接近，攻擊、面向與命中規則繼續由共同基底持有。
 */
UCLASS(abstract)
class AFightingCpuCharacter : public AFightingCharacter
{
	GENERATED_BODY()

public:
	
	/** 設定 Controller 類別與自動接管，並初始化碰撞與旋轉方式。 */
	AFightingCpuCharacter();

	/** GameMode 完成配對、定位及畫面初始化後通知；不以落地為就緒條件。 */
	void NotifyMatchReady() { bMatchReady = true; }
	/**
	 * 雙人對戰（主選單〈雙人對戰〉）時為 true：本角色改由 2P 鍵盤操作，正式 AI 與防禦覆寫都不使用。
	 * 每次查詢都讀目前 World 的戰鬥 GameMode；單人、挑戰與直接開 stage1 一律為 false。
	 */
	bool IsVersusControlled() const;
	/** 2P 目前按住的相對方向（6／4／Neutral）；只在雙人模式由 Tick 更新，供防禦判定與除錯使用。 */
	ERelativeDirection GetVersusRelativeDirection() const { return VersusRelativeDirection; }
	/** 正式開場就緒訊號；Possess 不會自行設定它。 */
	bool IsMatchReady() const { return bMatchReady; }
	/** 測試模式獨占移動時為 true；StateTree 與角色 Tick 共用此判定。 */
	bool IsTestMovementEnabled() const { return TestMovementMode != EFightingCpuTestMovementMode::Disabled; }
	/** 正式教學設定的唯讀值；情境保存後可暫停測試移動，不改實際 AI 行動資料。 */
	EFightingCpuTestMovementMode GetTestMovementMode() const { return TestMovementMode; }
	/** 與 Editor 屬性相同的設定入口；下一 Tick 由既有仲裁套用，情境結束須還原原值。 */
	void SetTestMovementMode(EFightingCpuTestMovementMode Mode) { TestMovementMode = Mode; }
	/** 正式 Task 送出單幀輸入；仍檢查正常資格與 Controller，不改寫場地或重力。 */
	void ApplyAIApproach(float Speed);
	/** 離開接近或失去控制時撤回 AI 輸入並恢復原最高速度，不凍結被動移動。 */
	void StopAIApproach();
	/** 正式攻擊 Task 在正常資格時呼叫：即時查詢唯一候選並等權抽選，只經共用 SubmitCommand 起招。
	 * 同一未完攻擊組重選 Task 時只恢復等待，不重送起手。沒候選／控制失效／播放拒絕回傳 Rejected。
	 */
	EFightingCommandResult TryStartAIAttack();
	/** 只有共同攻擊序列仍屬本次 AI 起手才為 true；合法預約交接及完整淡出都在同一組。 */
	bool IsAIAttackGroupActive() const { return AIAttackSequence != 0 && AIAttackSequence == GetAttackSequenceSerial(); }
	/** 攻擊 Task 每幀觀察正式 Preorder，每一招只在第一個合法觀察點依本招 Link 快照選擇並提交一次。
	 * 接上的下一招另有一次機會，因此攻擊組沿 Link 一路銜接到沒有後續為止（Week 11 三段連段）。
	 * 同一招的 Rejected、過期、受擊清預約及 Task 重選皆不補送；沒有合法窗口則不消耗機會或回溯時間。
	 */
	void TrySubmitAIFollowup();
	/** 停用／失效時放棄本組後續權限；不取消已開始的動作，恢復控制後也不能重認領原攻擊。 */
	void ReleaseAIAttackGroup() { AIAttackSequence = 0; }
	/** 驗收注入固定亂數序列；不改候選權重、攻擊規則或目前狀態，正常遊戲使用每個角色的新種子。 */
	UFUNCTION(BlueprintCallable, Category = "CPU AI|Debug")
	void SetAIRandomSeed(int32 Seed) { AIRandom.Initialize(Seed); }
	/** 非零且不同於最後觀察值才是新序列；相同 Link 序列不補抽。 */
	static bool IsNewDefenseSequence(uint64 LastObservedSequence, uint64 CurrentSequence)
	{
		return CurrentSequence != 0 && CurrentSequence != LastObservedSequence;
	}
	/** 第一次看見非零序列就更新觀察值並回傳 true；呼叫端無論當下階段或資格都不得延後消耗。 */
	static bool ConsumeNewDefenseSequence(uint64& LastObservedSequence, uint64 CurrentSequence)
	{
		if (!IsNewDefenseSequence(LastObservedSequence, CurrentSequence)) { return false; }
		LastObservedSequence = CurrentSequence;
		return true;
	}
	/** 正式機率採半開區間 Roll < Chance；FRandomStream::FRand 回傳 [0,1)。 */
	static bool EvaluateDefenseRoll(float Roll, float Chance) { return Roll < Chance; }
	/** 純規則：防禦意圖優先度。Forced 為 CpuForced、Disabled 為 None，Auto 才看正式 AI 是否 Defending（CpuAI）。 */
	static EFightingDefenseSource ResolveDefenseIntent(EFightingCpuDefenseOverride Override, bool bAIDefending);
	/** 覆寫的指令字面（auto／on／off），供 Debug 文字與指令 Log 共用。 */
	static const TCHAR* GetDefenseOverrideName(EFightingCpuDefenseOverride Override);
	/** 純規則：只有 Auto 且當幀合格才做正式抽選；on／off 期間不抽選、不進 DefensePrepare。 */
	static bool CanRollAIDefense(EFightingCpuDefenseOverride Override, bool bEligible) { return Override == EFightingCpuDefenseOverride::Auto && bEligible; }
	/**
	 * 設定防禦覆寫並立即依新意圖更新 Neutral／Defending；不截斷已開始的 Blockstun 或反應動作，也不清正式決策記憶，
	 * 進行中的 AI 防禦週期自然收尾。相同值直接返回。
	 */
	UFUNCTION(BlueprintCallable, Category = "CPU AI|Debug")
	void SetDefenseOverride(EFightingCpuDefenseOverride Override);
	/** 目前防禦覆寫；Auto 表示交還 StateTree。 */
	UFUNCTION(BlueprintPure, Category = "CPU AI|Debug")
	EFightingCpuDefenseOverride GetDefenseOverride() const { return DefenseOverride; }
	/**
	 * 覆寫優先；Auto 時正式 Defending 且對手序列仍是追蹤中的同一序列才回報 CpuAI。
	 * 終態（KnockedOut／Victory）一律 None；其他狀態不看 AssumedState（與舊 CpuAlwaysDef 相同）：覆寫 on 的 CPU 在 Attacking／Hitstun 中被打仍為防禦命中。
	 */
	virtual EFightingDefenseSource EvaluateDefenseIntentAs(ECombatState AssumedState) const override;
	/** StateTree 每次正式取得控制時清除舊決策，並把已存在的對手序列標為看過。 */
	void StartAIDefenseControl();
	/** 控制失效、參數無效或世界收尾時清除正式決策；不停止已播放的反應 Montage。 */
	void ClearAIDefenseState(bool bMarkCurrentSequenceSeen);
	/** Evaluator 每幀提供當下資格與根參數；角色保存一次性序列、RNG 與遊戲時間生命週期。 */
	void UpdateAIDefenseDecision(bool bEligible, float ReactionTime, float Chance);
	/** Wait Task 進場後消耗防禦週期完成旗標；相同序列仍保持已看過。 */
	void ConsumeAIDefenseWaitPending();
	/** 角色端仍在反應時間內，StateTree 應維持 DefensePrepare。 */
	bool IsAIDefensePreparing() const { return AIDefensePhase == EFightingCpuDefensePhase::Preparing; }
	/** 反應時間已完成且同一攻擊序列仍存在，正式命中可回報 CpuAI 防禦。 */
	bool IsAIDefending() const { return AIDefensePhase == EFightingCpuDefensePhase::Defending; }
	/** 序列與反應皆收尾，StateTree 應轉入既有決策等待。 */
	bool IsAIDefenseWaitPending() const { return AIDefensePhase == EFightingCpuDefensePhase::WaitPending; }
	/** Preparing 到 WaitPending 皆會阻擋一般接近與起手，避免同一幀攻防並行。 */
	bool IsAIDefenseCycleActive() const { return AIDefensePhase != EFightingCpuDefensePhase::None; }
	/** 供既有 Combat Debug 顯示控制意圖、階段、當下水平距離、近戰記憶、選招與遊戲秒等待。
	 * 原因讀正式 Controller 仲裁與共同行動資格；不送指令、不改近戰記憶或任何決策。
	 */
	UFUNCTION(BlueprintPure, Category = "CPU AI|Debug")
	FString GetAIDebugText() const;

	/** StateTree 公開唯讀觀察；由 Evaluator／Task 更新，供教學與驗收使用。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI")
	FName AIStage = TEXT("NotReady");
	/** Evaluator 量測的水平中心距離，單位 cm；不代表 Hitbox 射程。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI")
	float AIDistance = 0.0f;
	/** Evaluator 的 100／120 cm 遲滯結果，重新啟動時重新初始化。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI")
	bool bAIInMeleeRange = false;
	/** 最近一次準備提交的招式 ID；None 表示本次決策沒有候選，僅供觀察、不作為下一次選招快取。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI")
	FName AISelectedCommandId;
	/** 決策等待剩餘遊戲秒數，由等待 Task 更新；暫停不扣減，退出等待歸零。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI")
	float AIWaitRemaining = 0.0f;
	/** 正式防禦決策階段；StateTree 的 DefensePrepare／Defense／Wait 只呈現並推進此狀態。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI|Defense")
	EFightingCpuDefensePhase AIDefensePhase = EFightingCpuDefensePhase::None;
	/** 本次決策追蹤的 1P 攻擊序列；零表示沒有進行中的防禦週期。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI|Defense")
	int64 AIDefenseSequence = 0;
	/** 最近一次合格抽選的 [0,1) 亂數；未抽選時為 -1。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI|Defense")
	float AIDefenseRoll = -1.0f;
	/** 防禦準備剩餘遊戲秒數；離開 Preparing 後歸零。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI|Defense")
	float AIDefenseRemaining = 0.0f;


protected:
	/** 清實際 AI 攻防與等待資料，保留意圖、防禦覆寫、亂數、測試移動與教師設定。 */
	virtual void ResetRoundCombat() override;

	/** 在 StateTree 與 Movement 之前仲裁控制來源；不在此實作決策流程。 */
	virtual void Tick(float DeltaSeconds) override;

	/** CPU 離開世界前停止 Controller 任務，再交由共同基底清理攻擊。 */
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;
	/** 準備期間任何未防禦的合法命中都放棄本次防禦，即使 HP 已為零或反應 Montage 缺失。 */
	virtual void OnHitResolved(EFightingDefenseSource DefenseSource, int32 Deducted) override;

	/**
	 * Editor 用的 CPU 移動來源，預設關閉；啟用時提供向 1P 靠近或遠離的慢／快四個選項。
	 * 啟用會暫停正式 AI；即使從 Editor 修改 runtime 屬性，下個 Tick 也先仲裁再移動。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CPU Test Movement")
	EFightingCpuTestMovementMode TestMovementMode = EFightingCpuTestMovementMode::Disabled;

private:
	/** 使用共同正常地面資格，只有測試模式取得控制時提供相對移動。 */
	void UpdateTestMovement();
	/**
	 * 雙人模式的 2P 輸入：每幀讀本機 1P Controller 的鍵盤狀態（← → ↑ ↓、小鍵盤 1／2），
	 * 依 1P 相同規則移動、分類 6／4、在按下當幀經共用 SubmitCommand 出 X／Y。
	 * 非 Fight 時只更新按住狀態並清方向，避免回合間按住的鍵在下一回合誤觸發。
	 */
	void UpdateVersusInput();
	/** 2P 相對方向快照；防禦判定在命中當下讀取（最多晚一幀，與 Tick 順序無關）。 */
	ERelativeDirection VersusRelativeDirection = ERelativeDirection::Neutral;
	/** 上一幀小鍵盤 1／2 是否按住；自行做邊緣偵測，不依賴 Controller 與角色的 Tick 先後。 */
	bool bVersusAttackXHeld = false;
	bool bVersusAttackYHeld = false;
	/** 只由正式 GameMode 開場通知設定，不跨 Pawn 或 World 保存。 */
	bool bMatchReady = false;
	/** 暫時速度覆寫的保存值；沒有 AI 移動時不持有，避免污染快／慢測試基準。 */
	TOptional<float> PreviousMaxWalkSpeed;
	/** 每個角色獨立的抽選序列；只對唯一候選索引做 RandRange，不因啟停重設序列。 */
	FRandomStream AIRandom { FMath::Rand() };
	/** 唯一由成功起手建立的共同序列身分；不在 Task instance 保存，避免重選重設。 */
	uint64 AIAttackSequence = 0;
	/** 已做過後續決策的招式 ID；即使沒有候選或提交失敗，同一招也不重試。
	 * 以招式 ID 而非 Montage 區分步驟：Link 驗證禁止循環，同一攻擊組內 ID 不會重複出現，第三段重用第一段 Montage 仍有自己的機會。 */
	TOptional<int32> AIFollowupAttemptedCommandId;
	/** 已看過的最近 1P 攻擊序列；無資格與失敗抽選也會先寫入，避免補抽。 */
	uint64 LastObservedDefenseSequence = 0;
	/** Preparing／Defending／Finishing 所屬的固定序列。 */
	uint64 TrackedDefenseSequence = 0;
	/** Preparing 的 World 遊戲時間截止；暫停不前進。 */
	double DefenseReadyAt = 0.0;
	/** 除錯用防禦覆寫；預設 Auto，只由 SetDefenseOverride 改寫，Transient 不跨 PIE。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "CPU AI|Defense", meta = (AllowPrivateAccess = "true"))
	EFightingCpuDefenseOverride DefenseOverride = EFightingCpuDefenseOverride::Auto;
};
