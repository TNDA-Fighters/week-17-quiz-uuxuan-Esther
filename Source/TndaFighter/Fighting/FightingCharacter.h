// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DataTable/TndaCommandData.h"
#include "Fighting/Camera/FightingCameraTypes.h"
#include "FightingComboSettings.h"
#include "FightingCommandLink.h"
#include "FightingFeedbackSettings.h"
#include "GameFramework/Character.h"
#include "FightingCharacter.generated.h"

class UAnimInstance;
class USkeletalMesh;
class UAnimMontage;
class UAudioComponent;
class UAnimSequenceBase;
class UCapsuleComponent;
class UFightingHealthComponent;
class UFightingFeedbackSettings;
class UNiagaraComponent;
class UPrimitiveComponent;
class USceneComponent;
class USphereComponent;
struct FAnimMontageInstance;
struct FAnimNotifyEventReference;
struct FFindFloorResult;

/** 玩家移動輸入相對於目前對手方向的格鬥語意。 */
UENUM(BlueprintType)
enum class ERelativeDirection : uint8
{
	/** 沒有有效水平移動，或移動對對手方向的投影落在中立區間。 */
	Neutral UMETA(DisplayName = "Neutral"),

	/** 移動方向明確背離對手，對應格鬥數字方向 4。 */
	Backward4 UMETA(DisplayName = "Backward 4"),

	/** 移動方向明確朝向對手，對應格鬥數字方向 6。 */
	Forward6 UMETA(DisplayName = "Forward 6")
};

/** 目前反應鎖定的語意；防禦反應允許玩家持續後退防禦，挨打反應不允許。 */
UENUM(BlueprintType)
enum class EFightingReactionType : uint8
{
	/** 沒有正在播放且鎖定操作的防禦／挨打反應。 */
	None,
	/** 防禦命中播放的反應；玩家仍可在下一擊重新以即時後退輸入防禦。 */
	Defense,
	/** 實際扣血播放的挨打反應；玩家在完整淡出前不得改以後退防禦。 */
	Hit
};

/**
 * 離地軌跡（Airborne Arc）的執行期階段（ADR-0006、ADR-0008），越頂是第一個使用它的招式；只描述位移與碰撞的接管，不是戰鬥狀態。
 * 兩個非 None 階段期間，本角色的 Capsule 對 Pawn 改為 Ignore，雙方互不阻擋。
 */
enum class EFightingAirbornePhase : uint8
{
	/** 沒有接管位移；Pawn 回應維持進場時的設定。 */
	None,
	/** 離地 NotifyState 期間：由程式沿固定軌跡（形狀取自 Airborne Arc 標記）推進並依實際高度碰撞場地牆（ADR-0007），CharacterMovement 為 Flying。 */
	Driven,
	/** 離地中被中斷（受擊、收尾），或落地時段結束時腳下沒有地面：水平推進清除，改由重力落下，站穩後才分開並恢復互擋。 */
	Falling
};

/**
 * 每名角色同一時間恰好處於其中一種的集中式戰鬥狀態（ADR-0005）。
 * 移動、自動面向、出招、Root Motion 消耗、推擠資格與 CPU 行動資格一律由它決定；攻擊的四個階段是 Attacking 的子階段。
 * Defending 由每幀評估的防禦意圖在待機時進入／離開；HP 歸零那一擊進入 KnockedOut，對手擊倒且本招收尾後進入 Victory，
 * 兩者為終態，本週沒有回合 Reset。
 */
UENUM(BlueprintType)
enum class ECombatState : uint8
{
	/** 待機：可移動、可起手、可自動面向。 */
	Neutral,
	/** 攻擊中：從起手到完整收尾（含淡出）；`AttackPhase` 只在此狀態非 Idle。 */
	Attacking,
	/** 防禦狀態：具備非空防禦意圖的待機，權限與 Neutral 相同、不播動畫。 */
	Defending,
	/** 受擊硬直：一般命中後的反應鎖定，不可移動、出招或防禦。 */
	Hitstun,
	/** 防禦硬直：防禦命中後的反應鎖定；持續防禦意圖仍可防禦後續命中。 */
	Blockstun,
	/** 擊倒：歸零、出界或到期判負的終態（見 EFightingKnockOutCause）；不再接受命中與輸入。 */
	KnockedOut,
	/** 勝利：對手擊倒後的終態；不再接受輸入。 */
	Victory
};

/**
 * 進入 KnockedOut 的成因；共用敗北動作與清理，但回合仲裁須保留原因。
 * 出界及到期判負不改生命值（ADR-0007／0011），不能由終態推論 HP 必為 0。
 */
UENUM(BlueprintType)
enum class EFightingKnockOutCause : uint8
{
	/** 尚未擊倒。 */
	None,
	/** 生命值歸零的那一次命中。 */
	Depleted,
	/** 站穩在戰鬥區域以外的地面。 */
	RingOut,
	/** 正式幀末確認到期且目前 HP 較少；保留剩餘生命值。 */
	TimeOver
};

/** 合法命中在共用傷害入口採用的防禦來源。 */
UENUM(BlueprintType)
enum class EFightingDefenseSource : uint8
{
	/** 本次合法命中沒有任何防禦來源，應進入 Health 結算。 */
	None,
	/** 非 Shipping／Development 除錯指令對 CPU 的強制覆寫。 */
	CpuForced,
	/** CPU 正式 StateTree 決策已進入 Defending 且攻擊序列相符。 */
	CpuAI,
	/** 玩家在 CPU 命中當下的即時輸入與行動資格構成相對後退防禦。 */
	PlayerBackward
};

/**
 * Week 11 命中分類：依受擊方命中當下的攻擊階段決定，只產生標籤與 Log，不改變傷害、硬直或防禦判定。
 * 受擊方不在 Attacking 時不分類，因此連段只有第一擊帶分類。
 */
UENUM(BlueprintType)
enum class EFightingHitClassification : uint8
{
	/** 受擊方不在出招中（待機、防禦、硬直），不分類。 */
	None,
	/** 破招：受擊方在 Startup／Active 被打中，命中方不是剛從對方攻擊中恢復的一方。 */
	CounterHit,
	/** 截擊：受擊方在 Startup／Active 被打中，命中方是剛防禦或承受對方攻擊後恢復的一方。 */
	Interrupt,
	/** 確反：受擊方在 Link／Recovery 被打中，也就是收招空檔被罰。 */
	Punish
};

/**
 * 一次攻防交換定案後的幀優勢，以持有者自身的視角保存：正值為本角色有利、負值為不利。
 * 由共用戰鬥規則層在先恢復的一方到達可行動時刻當下寫入雙方；Debug 與 PIE 腳本只讀。
 */
USTRUCT(BlueprintType)
struct FFightingFrameAdvantage
{
	GENERATED_BODY()

	/** 是否已有定案結果；開場與重設後為 false。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Fighting Character|Frame Advantage")
	bool bValid = false;

	/** 本角色視角的幀優勢（設計幀，每秒 60，四捨五入）。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Fighting Character|Frame Advantage")
	int32 Frames = 0;

	/** 序列最後一擊是否被防禦（On Block）；false 為命中（On Hit）。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Fighting Character|Frame Advantage")
	bool bOnBlock = false;

	/** 本角色在該次交換中是否為攻擊方。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Fighting Character|Frame Advantage")
	bool bAttacker = false;

	/** 定案當下的 World 遊戲時間（秒）；Debug 用來判斷結果是否屬於目前的序列。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Fighting Character|Frame Advantage")
	double WorldTime = -1.0;
};

/**
 * 玩家與 CPU 共用的格鬥角色基底。
 *
 * 此類別保存由對局啟動流程建立的唯一對手參照，並從雙方位置提供戰鬥中點、穩定的水平對手方向與共同自動面向。
 * 它不搜尋或更換對手；角色面向只在一般地面狀態更新，避免與 Montage、Root Motion 或空中動作競爭。
 * 生命值元件、3 個 Hitbox 球體與 4 個 Hurtbox 膠囊也在此建立並附掛在 Mesh 骨骼，玩家與 CPU 對稱；
 * 尺寸與位移以各角色 Blueprint 保存值為準，C++ 只提供預設。
 */
UCLASS(abstract)
class AFightingCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	/** 正式接觸結果只在受理命中後發布；測試及其他 C++ 接收者可觀察，不使用 Debug 通知。 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnCombatFeedback, const FFightingCombatFeedback&);
	FOnCombatFeedback OnCombatFeedback;

	/** Blueprint 依此事件和集中設定選擇音效與特效。 */
	UFUNCTION(BlueprintImplementableEvent, Category = "Fighting Character|Feedback")
	void ReceiveCombatFeedback(const FFightingCombatFeedback& Feedback);

	/** Blueprint 取得事件後使用共用設定播放；此入口負責登記與回合清理。 */
	UFUNCTION(BlueprintCallable, Category = "Fighting Character|Feedback")
	void PlayCombatFeedback(const FFightingCombatFeedback& Feedback, const FFightingFeedbackSelection& Selection);
	/** 正式 Active 開始時通知 Blueprint 依當次 Montage 選拖尾；揮空也通知。 */
	UFUNCTION(BlueprintImplementableEvent, Category = "Fighting Character|Feedback")
	void ReceiveAttackTrail(UAnimMontage* Montage, int32 MontageInstanceId);
	/** Blueprint 選完 Niagara 後交由角色附掛、登記及清理元件。 */
	UFUNCTION(BlueprintCallable, Category = "Fighting Character|Feedback")
	void PlayAttackTrail(UAnimMontage* Montage, int32 MontageInstanceId, UNiagaraSystem* System);
	/** 首次可站立地面通知 Blueprint 從共用 DA 選落地聲與兩路 Niagara。 */
	UFUNCTION(BlueprintImplementableEvent, Category = "Fighting Character|Feedback")
	void ReceiveLandingFeedback(FVector Location, FVector Normal, int32 LandingSerial);
	/** Blueprint 選完素材後同步交回；序號只接受本次接地事件，重複與晚到回呼無效。 */
	UFUNCTION(BlueprintCallable, Category = "Fighting Character|Feedback")
	void PlayLandingFeedback(int32 LandingSerial, const FFightingLandingFeedbackSelection& Selection);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fighting Character|Feedback")
	TObjectPtr<UFightingFeedbackSettings> FeedbackSettings;

	/** 關閉表現時只略過事件；命中、傷害、硬直與勝負仍照常結算。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fighting Character|Feedback")
	bool bEnableCombatFeedback = true;

	/** 正式 GameMode 的共同回合資格；非 Fight／沒有合法管理者時不接受新的戰鬥行動。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	bool IsRoundFight() const;
	/** 準備資格只看真實站穩的擂台地面，不依賴需 Fight 的一般行動資格。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	bool IsStandingOnArenaFloor() const;
	/** GameMode 定案或受理 Reset 時封住傷害及接招，保留本招動畫與正常收尾；不解除終態。 */
	virtual void CloseRoundCombat();
	/** 啟用共同資料更新 Tick；衍生類別仍可指定自己的 Tick Group。 */
	AFightingCharacter();

	/** 相容入口；轉交 SubmitCommand，只有當次已起招回傳 true，已預約仍回傳 false。 */
	UFUNCTION(BlueprintCallable, Category = "Fighting Character|Attack", meta = (AutoCreateRefTerm = "Directions"))
	virtual bool TryExecuteCommand(FName Command, const TArray<int32>& Directions);

	/** 玩家與 CPU 共用單筆語意預約；方向在輸入當下凍結，下一招在消耗時重新選取。 */
	UFUNCTION(BlueprintCallable, Category = "Fighting Character|Attack", meta = (AutoCreateRefTerm = "Directions"))
	virtual EFightingCommandResult SubmitCommand(FName Command, const TArray<int32>& Directions);

	/** 共同攻擊序列身分：成功一般起手遞增，合法交接保持同值，完整收尾後回傳零。
	 * 僅在同一角色生命週期比較，供決策追蹤攻擊組；不以招式 ID 或 CameraShot request 代替播放生命週期。
	 */
	uint64 GetAttackSequenceSerial() const { return IsAttacking() ? AttackSequenceSerial : 0; }

	/** 目前戰鬥狀態；所有資格判斷與 Debug 都讀這個值，不讀任何分散旗標。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	ECombatState GetCombatState() const { return CombatState; }
	/** 攻擊播放與淡出期間為 true；等同 `GetCombatState() == Attacking`。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	bool IsAttacking() const { return CombatState == ECombatState::Attacking; }
	/** 純規則：狀態可否從 From 轉移到 To。KnockedOut 與 Victory 是終態，只能轉移到自身；其餘轉移都合法。 */
	static bool CanTransitionCombatState(ECombatState From, ECombatState To);
	/** 純規則：該狀態可否主動移動與起手；只有 Neutral 與 Defending 為 true。 */
	static bool IsCombatStateActionable(ECombatState State) { return State == ECombatState::Neutral || State == ECombatState::Defending; }
	/** 純規則：該狀態是否為反應鎖定（Hitstun／Blockstun）。 */
	static bool IsCombatStateStunned(ECombatState State) { return State == ECombatState::Hitstun || State == ECombatState::Blockstun; }
	/** 純規則：該狀態是否為終態（KnockedOut／Victory）；終態不接受命中、輸入與 SubmitCommand，但持續自動面向。 */
	static bool IsCombatStateEnded(ECombatState State) { return State == ECombatState::KnockedOut || State == ECombatState::Victory; }
	/**
	 * 純規則：對手是否擊倒時自己應處的狀態。對手擊倒且自己非終態、非 Attacking 時立即 Victory；
	 * Attacking 維持原狀等本招完整收尾（FinishAttack 再判一次）；同幀雙倒（自己也 KnockedOut）沒有 Victory。
	 */
	static ECombatState ResolveVictoryState(ECombatState Self, bool bOpponentKnockedOut);
	/**
	 * 出界純規則：站穩在地面（不在離地軌跡期間）且腳下不是戰鬥區域時為 true。
	 * 自己或對手已是終態時勝負已定，一律 false；離地、落下中或站在戰鬥區域上也是 false。
	 */
	static bool ShouldRingOut(bool bStandingOnGround, bool bOnArenaFloor, ECombatState Self, ECombatState Opponent);
	/** 擊倒成因；未擊倒為 None。供 Debug 與 PIE 腳本區分 HP 歸零與出界。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	EFightingKnockOutCause GetKnockOutCause() const { return KnockOutCause; }
	/** 純規則：待機時依防禦意圖決定應處於 Neutral 或 Defending；非待機狀態原樣回傳，不受意圖影響。 */
	static ECombatState ResolveIdleState(ECombatState Current, EFightingDefenseSource Intent);
	/**
	 * 目前防禦意圖來源：None／CpuForced／CpuAI／PlayerBackward。這是持續判定，每幀在命中結算前用來更新 Defending，
	 * 命中當下也呼叫同一函式決定是否為防禦命中，因此 Debug 顯示與結算永遠一致。等同以目前戰鬥狀態呼叫
	 * EvaluateDefenseIntentAs；基底角色永遠 None，玩家讀即時後退輸入與戰鬥狀態，CPU 讀防禦覆寫與正式 AI 階段。不改變任何狀態。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	EFightingDefenseSource EvaluateDefenseIntent() const { return EvaluateDefenseIntentAs(CombatState); }
	/** 列舉原名（CpuForced／PlayerBackward…），供 Debug 文字、指令 Log 與 PIE 腳本穩定比對。 */
	static FString GetDefenseSourceName(EFightingDefenseSource Source);

	/** 受擊與未來 KO／回合流程共用；只清預約與 Timer，Reason 僅供 Log，不改變清理規則或窗口。 */
	UFUNCTION(BlueprintCallable, Category = "Fighting Character|Attack")
	void ClearCommandBuffer(FName Reason = NAME_None);

	/** 當次素材時間的四階段；中斷後停在 Recovery，完整收尾才回 Idle。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Attack")
	EFightingAttackPhase AttackPhase = EFightingAttackPhase::Idle;

	/** 唯讀預約與時間資料供 Debug；不能從這裡改寫下一招。 */
	const FFightingCommandBuffer& GetCommandBuffer() const { return CommandBuffer; }
	const FFightingAttackTiming& GetAttackTiming() const { return AttackTiming; }
	/** 回傳指定播放 instance 的素材秒數；完整收尾後為 0。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Attack")
	float GetAttackPosition() const;
	/** 有合法 Link、未中斷且位於 Preorder 至 Disable 才為 true。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Attack")
	bool IsCommandPreorderOpen() const;
	/** 接招窗口只包含 Enable 至 Disable，與整段 Link 階段不同。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Attack")
	bool IsCommandLinkOpen() const;
	/** 供 Blueprint、PIE 驗收與除錯唯讀觀察；過期預約輸出 None、空方向與 0 秒。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Attack")
	void GetCommandBufferStatus(FName& Attack, TArray<int32>& Directions, float& Remaining) const;
	/** 三種 Link Notify 共用派送；依來源 instance 當下位置統一更新與消耗。 */
	void HandleCommandLinkNotify(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference);

	/** 請求目前攻擊依資產設定淡出；重複呼叫不延長淡出，完整結束前仍保持鎖定。 */
	UFUNCTION(BlueprintCallable, Category = "Fighting Character|Attack")
	void CancelAttack();

	/** 回傳角色是否處於 Hitstun／Blockstun，供衍生角色停止專用移動來源與 PIE 腳本觀察；由戰鬥狀態推導。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	bool IsInReaction() const { return IsCombatStateStunned(CombatState); }
	/** 反應鎖定的正式類型：Blockstun 為 Defense、Hitstun 為 Hit，其餘為 None；由戰鬥狀態推導。 */
	EFightingReactionType GetReactionType() const
	{
		return CombatState == ECombatState::Blockstun ? EFightingReactionType::Defense
			: CombatState == ECombatState::Hitstun ? EFightingReactionType::Hit : EFightingReactionType::None;
	}
	/** 最近一次合法命中的規則結果；不依賴反應 Montage 是否成功播放。 */
	EFightingReactionType GetLastResolvedReactionType() const { return LastResolvedReactionType; }
	/** 最近一次合法命中結算採用的防禦來源；非防禦命中為 None。BlueprintPure 供 PIE 腳本核對「意圖與結算一致」。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	EFightingDefenseSource GetLastResolvedDefenseSource() const { return LastResolvedDefenseSource; }
	/**
	 * 一行摘要：名稱、戰鬥狀態、HP 目前／最大、目前招式 ID 與語意、AttackPhase、硬直剩餘秒、防禦意圖來源、擊倒成因及正式回合資料；
	 * 供 `tnda.Debug.PrintFighters` 同時寫 Log 與畫面訊息，PIE 腳本也可直接核對欄位。只讀，不參與決策。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	FString GetFighterSummaryText() const;

	/**
	 * 命中分類的純規則：bTargetAttacking／TargetPhase 為受擊方命中當下的狀態，
	 * bHitterRecoveredFromTargetAttack 為命中方是否剛防禦或承受受擊方的攻擊後恢復（決定破招或截擊）。
	 */
	static EFightingHitClassification ClassifyHit(bool bTargetAttacking, EFightingAttackPhase TargetPhase, bool bHitterRecoveredFromTargetAttack);

	/**
	 * 幀優勢定案的純規則：任一方可行動才定案並回傳 true。攻擊方先恢復時取受擊方剩餘鎖定（正值），
	 * 受擊方先恢復時取攻擊方剩餘攻擊期間（負值），同時恢復為 0；剩餘秒數以設計幀四捨五入。未定案輸出 0。
	 */
	static bool ResolveFrameAdvantage(bool bAttackerActionable, bool bDefenderActionable, float AttackerRemainingSeconds, float DefenderRemainingSeconds, int32& OutFrames);

	/** 秒數換算為設計幀（每秒 60）並四捨五入；負值視為 0。 */
	static int32 SecondsToDesignFrames(float Seconds);

	/** 最近一次定案的幀優勢（本角色視角）；尚未定案時 bValid 為 false。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Frame Advantage")
	FFightingFrameAdvantage LastFrameAdvantage;

	/** 本角色最近一次被打中時的命中分類；None 表示最近一次沒有分類。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Frame Advantage")
	EFightingHitClassification LastReceivedHitClassification = EFightingHitClassification::None;

	/** LastReceivedHitClassification 寫入時的 World 遊戲時間（秒）；從未分類為 -1。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Frame Advantage")
	double LastReceivedHitClassificationTime = -1.0;

	/**
	 * 連段擊數的純規則（Week 12）：受擊方在命中當下仍處於 Hitstun，代表上一擊的受擊硬直尚未結束，本擊延續連段（擊數 +1）；
	 * 否則本擊是新連段的第一擊（回傳 1）。只在未被防禦的命中呼叫，所以被擋與揮空都不會增加擊數。
	 * bTargetInHitstun 為 true 但 PreviousComboHitCount 已是 0（理論上不應發生）時保守視為第一擊。
	 */
	static int32 ResolveComboHitCount(bool bTargetInHitstun, int32 PreviousComboHitCount);

	/**
	 * 連段結束的純規則（Week 12）：只有離開 Hitstun 才結束——恢復可行動（Neutral／Defending）、防禦成功（Blockstun）
	 * 或被擊倒（KnockedOut）。Hitstun 中再被命中只重新起算硬直，不經狀態轉移，因此不會誤判為結束。
	 */
	static bool ShouldEndCombo(ECombatState FromState, ECombatState ToState);

	/**
	 * 連段傷害倍率的純規則（Week 12）：第 ComboHit 擊的倍率 = max(Floor, 1 − Step × (ComboHit − 1))，結果夾在 [0, 1]。
	 * ComboHit 小於等於 1（第一擊或不在連段）固定回傳 1，確保第一擊全額。Step 與 Floor 來自 `UFightingComboSettings`，
	 * 呼叫端不得傳入寫死的數字；超出 [0, 1] 的值先夾回範圍，避免 ini 被手改成非法值時出現負倍率或放大。
	 */
	static float ResolveComboScale(int32 ComboHit, float Step, float Floor);

	/**
	 * 把原始傷害乘上總倍率並轉回整數的純規則（Week 12）。RawDamage 小於等於 0 回傳 0（沿用 Damage 表「0 代表命中但不扣血」）；
	 * 大於 0 時依 Rounding 處理小數，結果至少 1，滿足「每擊至少扣 1」。為避免浮點誤差（例如 20 × 0.9 = 18.0000005）
	 * 讓 Ceil 多進一位或 Floor 少一位，進位與捨去前先以 1e-4 的容差修正。
	 */
	static int32 ResolveScaledDamage(int32 RawDamage, float Multiplier, EFightingDamageRounding Rounding);

	/**
	 * 破招傷害倍率的純規則（Week 12）：只有分類為 CounterHit 才回傳設定倍率（低於 1 時夾成 1），
	 * 截擊 Interrupt、確反 Punish 與未分類命中依作業規格維持原結果，回傳 1。結果與連段倍率相乘後交給 `ResolveScaledDamage`。
	 */
	static float ResolveCounterHitDamageMultiplier(EFightingHitClassification Classification, float CounterHitMultiplier);

	/**
	 * 受擊硬直幀數的純規則（Week 12）：CounterHit 時在 Damage 表 Hitstun 上加 BonusFrames（負值視為 0），其他分類回傳原值。
	 * BaseHitstun 小於等於 0（只扣血不硬直的招式）時一律回傳原值，破招不會讓原本不硬直的招式突然產生硬直。
	 */
	static int32 ResolveHitstunFrames(int32 BaseHitstun, EFightingHitClassification Classification, int32 BonusFrames);

	/**
	 * 本角色目前承受中的連段擊數（Week 12）；0 表示不在連段中，1 表示剛吃下連段第一擊。
	 * 由對手的 `TryApplyHit` 在套用傷害與硬直前寫入；`SetCombatState` 離開 Hitstun 時歸零並記 `Combo end` Log。
	 * 玩家與 CPU 共用此欄位與規則；Details 面板可在 PIE 中檢視。
	 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Combo")
	int32 ReceivedComboHitCount = 0;

#if !UE_BUILD_SHIPPING
	/** 僅供 Development packaged acceptance 在不修改資產的前提下模擬反應 Montage 遺失；一般 Gameplay 不可呼叫。 */
	void OverrideReactionMontagesForAcceptance(UAnimMontage* InDefenseMontage, UAnimMontage* InHitReactionMontage);
#endif

	/** 本次已接受的語意；完整收尾後清為 None，拒絕的輸入不會覆寫它。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Attack")
	FName CurrentCommand = NAME_None;

	/** 本次選中招式資料的獨立快照；有效 Reimport 不改寫它，完整收尾後清空。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Attack")
	FTndaCommand CurrentAttack;

	/** 攻擊播放與自身 BlendOut 期間回傳已接受的構圖列舉、招式 ID 與啟用序號。 */
	FFightingCameraShotRequest GetActiveCameraShotRequest() const;

	/** 本角色造成有效命中（一般命中與格擋）的累計次數；攝影機只讀取它來偵測新的震動事件（hit-push-shake）。 */
	uint32 GetCameraShakeEventSerial() const { return CameraShakeEventSerial; }

	/**
	 * 指定本角色在當次對局中的唯一對手。
	 * 無效、自身或與既有有效配對不同的角色會被拒絕；相同角色可安全重複指定。
	 */
	bool SetOpponent(AFightingCharacter* InOpponent);

	/** 回傳由 GameMode 建立的弱對手參照；對手已失效或尚未配對時回傳 nullptr。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Opponent")
	AFightingCharacter* GetOpponent() const { return Opponent.Get(); }

	/** 在雙方 CharacterMovement 完成本幀後，於攝影機與命中快照之前協調尚未完成的攻擊位移。 */
	void ResolveAttackRootMotionPush();

	/**
	 * 取得雙方世界位置的中點。
	 * 尚未配對或對手已失效時輸出零向量並回傳 false。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Opponent")
	bool TryGetCombatMidpoint(FVector& OutCombatMidpoint) const;

	/**
	 * 取得由本角色指向對手的最後有效水平單位向量。
	 * 水平距離不大於 10 cm 時沿用歷史值；尚無歷史值或對手無效時輸出零向量並回傳 false。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Opponent")
	bool TryGetOpponentDirection(FVector& OutDirection) const;

	/**
	 * 回報角色是否處於一般地面待機或移動狀態。
	 * 攻擊鎖定、離地、播放 Montage 或使用 Root Motion 時回傳 false，供推擠與自動面向共用資格判定。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	bool IsInNormalGroundState() const;

	/**
	 * 是否正處於離地軌跡期間：從起跳到落地分開完成，含空中被中斷後的自然落下。
	 * 期間雙方 Capsule 互不阻擋；攝影機據此鎖定角度，PIE 腳本據此觀察。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	bool IsAirborneArcActive() const { return AirbornePhase != EFightingAirbornePhase::None; }

	/**
	 * 本次攻擊是否已越過對手（CONTEXT「越過」）：本次攻擊已起跳、起跳時對手在面向前方，且以雙方當下位置算出的對手方向與起跳面向相反。
	 * 未起跳、起跳時對手不在前方、不帶離地段、沒有對手或方向尚未有效時為 false。帶離地軌跡的無傷害招式以它作為預約窗口的閘門（ADR-0009）；
	 * Combat Debug 與情境指令也讀這個查詢，不另外推算。
	 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	bool HasCrossedOpponent() const;
	/** 「越過」的純規則：起跳面向與對手方向的水平點積小於 0；任一方為零向量回傳 false。 */
	static bool IsCrossed(const FVector& TakeoffDirection, const FVector& OpponentDirection);

	/**
	 * 離地軌跡落地時的分開落點純規則。雙方水平距離小於 ContactDistance 才回傳 true。
	 * OutPrimary 在離地者目前所在的一側（重疊較少的一側）、與對手恰好接觸；完全重合時視為未過中心，取起跳側。
	 * OutAlternate 是對手另一側的接觸位置，供 Primary 被場地邊界擋住時使用。兩者都沿雙方水平連線，Z 沿用 JumperLocation。
	 */
	static bool ResolveAirborneLandingTargets(const FVector& JumperLocation, const FVector& OpponentLocation,
		const FVector& TakeoffLocation, float ContactDistance, FVector& OutPrimary, FVector& OutAlternate);

	/**
	 * 離地軌跡預判落點的純規則：回傳整段水平距離的縮放比例，讓落點不與對手重疊（landing-prediction）。
	 * FinalDistance 是本招完整水平距離；OpponentAlong／OpponentLateral 是對手相對起跳點、沿起跳面向與垂直方向的距離。
	 * 預定落點與對手中心的距離不足 ContactDistance 時，已越過對手投影就延伸到對手另一側、未越過就縮短到對手前方
	 * （縮短後不到 0 改取另一側）；對手橫向已錯開或落點本來就不重疊時回傳 1。結果夾在 MinScale～MaxScale。
	 */
	static float ResolveAirborneLandingScale(float FinalDistance, float OpponentAlong, float OpponentLateral,
		float ContactDistance, float MinScale, float MaxScale);

	/** 純計算雙方世界位置的中點，供不依賴 World 的規則測試與執行期查詢共用。 */
	static FVector CalculateCombatMidpoint(const FVector& FirstLocation, const FVector& SecondLocation);

	/**
	 * 依雙方位置更新水平對手方向。
	 * 水平距離大於 10 cm 時寫入新的單位向量；否則保留傳入歷史值，並以回傳值表示是否已有有效方向。
	 */
	static bool UpdateHorizontalOpponentDirection(
		const FVector& CharacterLocation,
		const FVector& OpponentLocation,
		FVector& InOutLastValidDirection);

	/**
	 * 將本次世界移動方向相對於對手方向分類為 4／6／Neutral。
	 * 兩個向量都會先移除 Z 並正規化；Dot Product 嚴格大於 0.1 為 6、嚴格小於 -0.1 為 4。
	 */
	static ERelativeDirection ClassifyRelativeDirection(
		const FVector& WorldMovementDirection,
		const FVector& OpponentDirection);

	/**
	 * Damage Begin／Tick 核對資產、播放者及 EventReference 的 instance ID；只有目前素材位置在 Active 範圍才開啟。
	 * 依 CurrentAttack.Hitbox 選元件並開啟 QueryOnly；舊通知、過期範圍與已中斷播放一律忽略。
	 */
	void BeginActiveHitbox(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference);

	/** Damage End 核對本次播放身分與實際位置後關閉 Hitbox；UpdateAttack／FinishAttack 另負責保險清理。 */
	void EndActiveHitbox(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference);

	/** 命中規則的純判定結果，供不依賴 World 的測試與連續軌跡結算共用。 */
	enum class EHitRule : uint8
	{
		/** 全部條件成立，應登記命中。 */
		Hit,
		/** 候選不屬於本次攻擊的 Active 時間。 */
		Inactive,
		/** 對方不是本角色的唯一對手（含自己）。 */
		NotOpponent,
		/** 對手已在 KnockedOut／Victory 終態，之後的候選一律不成立、不扣血、不播反應，也不消耗本招命中。 */
		TargetEnded,
		/** 對手部位不在本招的 Hurtboxes 清單內，完全忽略。 */
		HurtboxNotAllowed,
		/** 對手已在本次攻擊期間命中過。 */
		AlreadyHit
	};

	/**
	 * 命中判定的純規則：bActive 為「候選接觸屬於本次攻擊的 Active 時間」，bIsOpponent 為「Target 等於唯一對手」，
	 * bTargetEnded 為對手是否已在 KnockedOut／Victory 終態，HurtboxBone 為對手 Hurtbox 骨骼名（不是對手 Hurtbox 時傳 None），
	 * bAlreadyHit 為對手是否已在 HitCharacters。依規格順序回傳第一個不成立的原因；不查表也不扣血。
	 */
	static EHitRule EvaluateHitRule(bool bActive, bool bIsOpponent, bool bTargetEnded, const TArray<FName>& AllowedHurtboxes, FName HurtboxBone, bool bAlreadyHit);

	/** 命中規則通過並套用 Health 之後的唯一結果，供 TryApplyHit 與不依賴 World 的 Automation 共享。 */
	enum class EHitOutcome : uint8
	{
		/** 防禦意圖成立：不套用 Health，依 Damage Row 的 Blockstun 進入 Blockstun。 */
		Guard,
		/** 命中後 HP 仍大於 0 且 Hitstun 大於 0：進入 Hitstun 並播挨打動作。 */
		Hitstun,
		/** 命中後 HP 仍大於 0 但 Hitstun 為 0：只扣血，不改狀態、不播反應。 */
		DamageOnly,
		/** 這一擊使 HP 歸零：不播挨打、不進 Hitstun，延後套用進入 KnockedOut 並播結束動作。 */
		KnockedOut
	};

	/**
	 * 防禦優先於任何硬直與 HP 資料；非防禦命中以 Damage 表的 Hitstun 幀與命中後 HP 決定結果，
	 * 不再以實際扣血量把關反應，因此 Damage 為 0 但 Hitstun 大於 0 仍進入 Hitstun。
	 */
	static EHitOutcome EvaluateHitOutcome(bool bDefenseHit, int32 HitstunFrames, int32 HealthAfter);

	/** 設計幀固定每秒 60；負值視為 0。硬直在命中當下換算，不在出招時快照（ADR-0005）。 */
	static float ConvertDesignFramesToSeconds(int32 Frames);

	/** 目前硬直計時器的剩餘遊戲秒數；沒有硬直時為 0，供 Debug 與 PIE 腳本觀察。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|State")
	float GetStunRemainingSeconds() const;

	/** 目前 Active 階段開啟中的 Hitbox；非 Active 為 nullptr，供除錯繪製。 */
	USphereComponent* GetActiveHitbox() const { return ActiveHitbox; }

#if !UE_BUILD_SHIPPING
	/** 正式非格擋命中已扣血並排入反應後的開發觀察事件；幀末仍會處理另一方命中及出界，不代表回合結果。 */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FDebugHitResolved, AFightingCharacter*, AFightingCharacter*, uint64);
	static FDebugHitResolved OnDebugHitResolved;
	/** 只有啟用既有 Combat Debug 時才保留最近一次實際檢查的線段端點。 */
	void SetCombatTraceDebugEnabled(bool bEnabled);
	/** 取得本次判定曾檢查的補查線段；關閉除錯時為空，不供 Gameplay 命中使用。 */
	const TArray<FVector>& GetCombatTraceSegments() const { return CombatTraceSegments; }
#endif

	/** 本角色最近一次命中對手時接觸到的對手 Hurtbox 與命中時的世界時間（秒）；除錯繪製據此在命中後一小段時間內標示該部位。 */
	const UCapsuleComponent* GetLastHitHurtbox(float& OutHitTime) const { OutHitTime = LastHitTime; return LastHitHurtbox.Get(); }

	/** 本角色的生命值元件；扣血由攻擊者在命中當下呼叫其 ApplyDamage()。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Combat")
	UFightingHealthComponent* GetHealthComponent() const { return Health; }

	/** 依骨骼名取得 Hitbox 球體（hand_r／hand_l／foot_r）；名稱不在清單時回傳 nullptr。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Combat")
	USphereComponent* FindHitbox(FName BoneName) const;

	/** 依骨骼名取得 Hurtbox 膠囊（head／pelvis／calf_l／calf_r）；名稱不在清單時回傳 nullptr。 */
	UFUNCTION(BlueprintPure, Category = "Fighting Character|Combat")
	UCapsuleComponent* FindHurtbox(FName BoneName) const;

	/** 判斷元件是否為本角色的 Hurtbox；是則輸出其骨骼名，供命中流程比對 Command 的 Hurtboxes 清單。 */
	bool TryGetHurtboxBone(const UPrimitiveComponent* Component, FName& OutBoneName) const;

	/** 依骨骼名索引的全部 Hurtbox，供除錯繪製走訪。 */
	const TMap<FName, TObjectPtr<UCapsuleComponent>>& GetHurtboxes() const { return Hurtboxes; }

protected:
	/** 進場時把判定元件統一回到靜止狀態：Hitbox NoCollision、Hurtbox QueryOnly，不受 Blueprint 誤改影響。 */
	virtual void BeginPlay() override;

	/** 每幀檢查攻擊播放者及資格，再更新方向；攻擊淡出期間仍不寫入面向。 */
	virtual void Tick(float DeltaSeconds) override;

	/** Actor／World 結束時先讓回呼失效並釋放本次播放，不等待動畫 Tick。 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** 引擎傳送角色後標記本幀軌跡不連續；測試傳送也不應掃過中間位置。 */
	virtual void TeleportSucceeded(bool bIsATest) override;

	/** 成功出招後清除衍生角色專用移動意圖；不清除仍按住的方向語意。 */
	virtual void ClearAttackMovementIntent();

	/** 共用命中已決定 Guard 或 Health 結果後通知目標；衍生角色只能更新自身決策記憶，不得回滾結果。 */
	virtual void OnHitResolved(EFightingDefenseSource DefenseSource, int32 Deducted);
	/**
	 * 以假定的戰鬥狀態評估防禦意圖；AssumedState 是資格判定用的狀態，不是目前狀態。
	 * 攻擊收尾與硬直到期以 Neutral 呼叫，才能在 Attacking／Hitstun 中一次算出「回到 Neutral 還是 Defending」，
	 * 轉移入口只記一行真實的來源→目標。基底永遠 None。
	 */
	virtual EFightingDefenseSource EvaluateDefenseIntentAs(ECombatState AssumedState) const;
	/**
	 * 依當下防禦意圖在 Neutral／Defending 之間切換；非待機狀態不動。每幀 Tick 與 CPU 覆寫切換後呼叫，
	 * 讓「原本可為 Neutral 且意圖非空」的角色不會有一幀停在 Neutral。
	 */
	void UpdateDefendingState();
	/** 攻擊收尾或硬直到期回到待機：以 Neutral 假定狀態評估意圖，一次轉移到 Neutral 或 Defending。 */
	void ReturnToIdle(const TCHAR* Reason);

	/** 自動面向的旋轉插值速度；0 代表符合資格時立即套用目標角度。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fighting Character|Facing", meta = (ClampMin = "0.0"))
	float FacingInterpolationSpeed = 10.0f;

	/** 最近一次有效水平對手方向換算出的世界 Yaw；近距離重疊期間保持不變。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Facing")
	float DesiredFacingYaw = 0.0f;

private:
#if WITH_DEV_AUTOMATION_TESTS
	/** 只讓 Automation 模擬 Montage 結束回呼的身分驗證；不提供一般 Gameplay 的狀態寫入入口。 */
	friend struct FFightingCharacterTestAccess;
#endif

	/** Montage 內一段開始含、結束不含的 Damage Notify Active 時間。 */
	struct FAttackActiveRange
	{
		/** Montage 的含入點。 */
		float Start = 0.0f;
		/** Montage 的排除終點。 */
		float End = 0.0f;
	};

	/** 出招時由本次動畫來源重建的局部姿勢；保存整段 Montage，避免 Reimport 混入同一次攻擊。 */
	struct FAttackPoseSample
	{
		/** 局部形狀所屬的 Montage 秒數。 */
		float MontageTime = 0.0f;
		/** Hitbox 在 Mesh 座標系的變換。 */
		FTransform HitboxComponentTransform = FTransform::Identity;
		/** 四個 Hurtbox 在同一動畫時刻的 Mesh 局部變換。 */
		FTransform HurtboxComponentTransforms[4];
	};

	/** 出招時保留自身 Hurtbox 的尺寸與元件來源，重建時不得使用已替換的 Mesh。 */
	struct FAttackCapsuleShape
	{
		/** 建立快照時的原元件，消失或替換後不可再命中。 */
		TWeakObjectPtr<UCapsuleComponent> Component;
		/** 此 Hurtbox 附掛的骨骼名稱，與本招 Command 白名單分開保存。 */
		FName Bone = NAME_None;
		/** 出招時元件相對骨骼的姿態。 */
		FTransform RelativeTransform = FTransform::Identity;
		/** 出招時的未縮放半徑，以 cm 計。 */
		double UnscaledRadius = 0.0;
		/** 出招時的未縮放半高，以 cm 計。 */
		double UnscaledHalfHeight = 0.0;
	};

	/** 同一 World Tick 結束時取得的實際 Hurtbox 中心線，不從另一方尚未更新的元件讀取。 */
	struct FCombatCapsuleFrame
	{
		/** 端點所屬的真實元件。 */
		TWeakObjectPtr<UCapsuleComponent> Component;
		/** 真實世界變換，供同時刻內插。 */
		FTransform Transform = FTransform::Identity;
		/** 膠囊中心線的兩端，單位 cm。 */
		FVector Start = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
		/** 已套用元件縮放的半徑。 */
		double Radius = 0.0;
		/** 中心至端點的距離，球形膠囊為零。 */
		double HalfSegment = 0.0;
	};

	/** 同一 World 時間的 Mesh 身分、播放進度及 Hurtbox 端點。 */
	struct FCombatFrame
	{
		/** 遊戲世界秒數；負值代表尚未擷取。 */
		float WorldTime = -1.0f;
		/** Mesh 世界變換，不能用 Actor 原點取代。 */
		FTransform MeshTransform = FTransform::Identity;
		/** 同幀 Mesh 身分；更換後不得跨幀連線。 */
		TWeakObjectPtr<USkeletalMesh> SkeletalMesh;
		/** 播放中的原 instance；非攻擊時無效。 */
		int32 AttackInstanceId = INDEX_NONE;
		/** 該 instance 在擷取時的動畫秒數。 */
		float MontagePosition = 0.0f;
		/** 與播放進度在同一 World 時點的四個真實 Hurtbox。 */
		FCombatCapsuleFrame Hurtboxes[4];
	};

	/** 雙方接觸先收集、再扣血，避免同幀處理順序影響結果。 */
	struct FAttackHitCandidate
	{
		/** 只允許當時唯一對手，弱參照避免延長生命週期。 */
		TWeakObjectPtr<AFightingCharacter> Target;
		/** 命中時的正式 Hurtbox 元件。 */
		TWeakObjectPtr<UCapsuleComponent> Hurtbox;
		/** 傷害 Log 與 Command 白名單比對用骨骼名。 */
		FName HurtboxBone = NAME_None;
		/** 最早接觸的 Montage 秒數。 */
		float MontageTime = 0.0f;
		/** 接觸來自跨幀補判，而非本幀端點。 */
		bool bCompensated = false;
		/** 同一求交比例內插所得的受擊膠囊表面位置與方向。 */
		FVector ContactLocation = FVector::ZeroVector;
		FVector ContactNormal = FVector::ForwardVector;
	};
	/** 世界整合測試透過友元設定精確邊界及注入舊通知，不新增遊戲用測試開關。 */
	friend class FFightingCommandHandoffTest;
	/** Week 11 CPU 連段測試同樣需要把 instance 定位到接招窗口。 */
	friend class FFightingCpuComboChainTest;

	/**
	 * 唯一的戰鬥狀態轉移入口：相同狀態直接返回且不記錄；違反 CanTransitionCombatState 時記 Warning 並拒絕。
	 * 成功時以 Log 記錄來源、目標與原因，供教學觀察；不在此播放動畫或清理攻擊，副作用留給呼叫端。
	 * 呼叫端先清理播放（Release*Playback）再轉移，Log 的來源才是真實的前一狀態，例如 Attacking 直接進 Hitstun。
	 */
	void SetCombatState(ECombatState NewState, const TCHAR* Reason);
	/** GameMode 是唯一可解除終態的擁有者；測試及 Blueprint 不能直接清角色內部狀態。 */
	friend class AFightingGameMode;
protected:
	/** 只供 GameMode 完整重設；先失效化 Timer／播放，再清攻防、碰撞及歷史，保留長期訂閱和教師設定。 */
	virtual void ResetRoundCombat();
private:
	/** Round／Match Reset 與 EndPlay 停止仍在播放的短聲音及 Niagara，不銷毀引擎管理的 AutoDestroy 元件。 */
	void ClearCombatFeedback();
	/** 正常離開 Active 可讓粒子消散；中斷及交接須立即斷開舊軌跡。 */
	void StopAttackTrail(bool bImmediate);
	/** RoundOver、Reset、EndPlay 立即清掉包含已停止發射但尚未消散的拖尾。 */
	void ClearAttackTrails();
	/** 只消耗越頂離地建立的資格；實際地板點由 CharacterMovement 的 floor query 提供。 */
	void PublishLandingFeedback(const FFindFloorResult& Floor);
	/** 音訊使用弱參照登記，避免延長 AutoDestroy 元件生命週期。 */
	TArray<TWeakObjectPtr<UAudioComponent>> FeedbackAudioComponents;
	/** 本角色發出的接觸效果；RoundOver 自然結束，Reset 才立即停用。 */
	TArray<TWeakObjectPtr<UNiagaraComponent>> FeedbackEffects;
	/** 當次 Active 的拖尾；停發後清除此參照，以免晚到通知碰到新招。 */
	TWeakObjectPtr<UNiagaraComponent> ActiveAttackTrail;
	/** 歷次拖尾弱參照，供 RoundOver／Reset 清理尚在消散的尾段。 */
	TArray<TWeakObjectPtr<UNiagaraComponent>> AttackTrailEffects;
	/** 每種缺素材與 Montage 僅警告一次，Reset 後重新計數。 */
	TSet<FName> MissingFeedbackWarnings;

	/** 驗證播放所需資料後才開始；交接保留 Attacking 與原面向，失敗不排入重試。 */
	bool StartAttack(FName Command, FTndaCommand Selected, bool bHandoff);
	/** 只在原 AnimInstance 查找指定 ID，找不到回傳 nullptr；不改變攻擊狀態。 */
	FAnimMontageInstance* GetAttackInstance() const;
	/** Stop 的委派可能晚於 Notify；結果未確認前暫停傷害與預約，自然淡出確認後仍依原窗口處理。 */
	bool IsAttackPlaybackConfirmed() const;
	/** EventReference 必須含本次 Montage instance ID，且角色仍由原 AnimInstance 播放。 */
	bool IsCurrentAttackNotify(const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) const;
	/** 同一次動畫更新的通知可亂序；一律以目前 instance 位置更新，階段只往前。 */
	void RefreshAttackTiming();
	/** 先消耗語意再查最新下一招；準備失敗仍保留原招收尾。 */
	bool ConsumeCommandBuffer();
	/** Timer 使用遊戲時間；回呼代次與期限複檢避免舊排程清掉新輸入。 */
	void ExpireCommandBuffer(uint64 Generation);
	/** 中斷開始即關碰撞與窗口，但鎖定等完整結束事件才解除。 */
	void HandleAttackBlendingOut(UAnimMontage* Montage, bool bInterrupted, TWeakObjectPtr<UAnimInstance> PlaybackOwner, int32 InstanceId);

	/** 當次起招從實際 Montage Notify 讀取的秒數快照；不隨目前播放中的資產編輯改寫。 */
	FFightingAttackTiming AttackTiming;
	/** 只保存語意與方向；不延長資料表 Row 生命週期。 */
	FFightingCommandBuffer CommandBuffer;
	/** 只有本角色持有的單次世界 Timer，可在受擊、收尾與 EndPlay 安全清除。 */
	FTimerHandle CommandBufferTimer;
	/** 中斷後晚到的 Notify 不能再開窗或啟用傷害。 */
	bool bAttackInterrupted = false;
	/** 已收到本次淡出結果；不能單用 IsStopped 區分自然淡出與外部中斷。 */
	bool bAttackBlendOutConfirmed = false;
	/** 本 instance 淡出後停止新增根位移；計數隨舊 instance 銷毀，不套到下一招。 */
	bool bAttackRootMotionStopped = false;

	/** 本幀原生移動前的起點與未經 Pawn 碰撞截短的世界水平根位移。 */
	float AttackRootMotionWorldTime = -1.0f;
	FVector AttackRootMotionStart = FVector::ZeroVector;
	FVector AttackRootMotionRequested = FVector::ZeroVector;
	/** 行走者在本幀 CharacterMovement 之前的位置，用來扣除已由原生移動完成的部分。 */
	float GroundMovementStartWorldTime = -1.0f;
	FVector GroundMovementStart = FVector::ZeroVector;
	float LastPairPushWorldTime = -1.0f;
	/** 淡出當幀移動元件可能已把根位移換成 Velocity；下一個 Actor Tick 清掉殘速。 */
	bool bClearRootVelocityNextTick = false;

	/** 離地軌跡目前的位移接管階段；None 以外代表 Capsule 對 Pawn 暫為 Ignore。 */
	EFightingAirbornePhase AirbornePhase = EFightingAirbornePhase::None;
	/** 本次攻擊是否已起跳過；StartAttack 重設，避免同一招在長幀或倒移位置下再次起跳。 */
	bool bAirborneArcUsed = false;
	/** 受擊或 RoundOver 不取消資格；首次真實接地或 Reset／EndPlay 才消耗。 */
	bool bLandingFeedbackPending = false;
	/** Blueprint 回呼只在正式落地事件的同步呼叫中受理一次。 */
	bool bLandingPlaybackPending = false;
	/** 每次合法接地遞增；舊 Blueprint 呼叫不得使用下一次接地資料。 */
	int32 LandingFeedbackSerial = 0;
	/** CharacterMovement 查得的地板碰撞點，聲光共用而非角色中心。 */
	FVector LandingFeedbackLocation = FVector::ZeroVector;
	/** 地板碰撞法線，讓兩路 Niagara 朝向實際接觸面。 */
	FVector LandingFeedbackNormal = FVector::UpVector;
	/** 發布落地事件當下的交手編號，供 Log 辨識跨交手事件。 */
	int32 LandingFeedbackMatch = 0;
	/** 發布落地事件當下的回合編號，供 Log 辨識 Reset 前後。 */
	int32 LandingFeedbackRound = 0;
	/** 起跳當下的 Actor 位置；軌跡高度以此 Z 為基準，完全重合時的退回側也以它判斷。 */
	FVector AirborneTakeoff = FVector::ZeroVector;
	/** 起跳當下面向的水平單位向量；整段軌跡固定，不追蹤對手。 */
	FVector AirborneDirection = FVector::ZeroVector;
	/** 本次離地的水平推進是否已被場地牆擋住；擋住後剩餘離地期間水平位置固定，只依軌跡改變高度。起跳時重設。 */
	bool bAirborneHorizontalBlocked = false;
	/** 起跳當下對手是否在起跳面向的前方；面向還在轉、背對對手起跳時為 false，這種跳躍從第一幀就「對手在後方」，不算越過。 */
	bool bAirborneOpponentAhead = false;
	/** 目前套用在水平距離上的預判落點縮放；起跳時直接設為當下的目標值，之後每幀以固定速率追上目標。 */
	float AirborneLandingScale = 1.0f;
	/** 上次寫入 Verbose Log 的縮放，變化超過門檻才再記一次。 */
	float AirborneLoggedLandingScale = 1.0f;
	/** 起跳前 Capsule 對 Pawn 的回應，落地後原樣還原，保留除錯指令設定的 Overlap。 */
	TEnumAsByte<ECollisionResponse> AirborneSavedPawnResponse = ECR_Block;

	/** 受擊推拉的總時長（秒）；與受擊動畫、移動速度無關的獨立進度（Week 08 移植）。 */
	static constexpr float HitPushDuration = 0.15f;
	/** 本次推拉的水平總位移（cm）；只在 InitHitPush 決定，EndHitPush 歸零。 */
	FVector HitPushTotalOffset = FVector::ZeroVector;
	/** 本次推拉已推進的秒數，範圍 [0, HitPushDuration]。 */
	float HitPushElapsed = 0.0f;
	/** 是否正在推拉；false 時 TickHitPush 不做任何事。 */
	bool bHitPushActive = false;
	/** 命中震動事件序號，初值 0；一般命中與格擋各遞增一次，揮空與重複接觸不遞增。 */
	uint32 CameraShakeEventSerial = 0;

	/** 只接受原 AnimInstance 與 instance ID 的結束事件，防止同資產舊回呼解除新攻擊。 */
	void HandleAttackEnded(UAnimMontage* Montage, bool bInterrupted, TWeakObjectPtr<UAnimInstance> PlaybackOwner, int32 InstanceId);

	/** 只接受原 AnimInstance 與 instance ID 的結束事件；只釋放播放身分，硬直由計時器解除。結束 Montage 也綁在此回呼（正常只在 EndPlay 停止時觸發）。 */
	void HandleReactionEnded(UAnimMontage* Montage, bool bInterrupted, TWeakObjectPtr<UAnimInstance> PlaybackOwner, int32 InstanceId);
	/**
	 * 同幀候選都完成規則結算後才進入硬直，避免先處理的一方取消另一方已成立的互擊；硬直 Frames 為 0 不排入。
	 * 已排入擊倒時不被硬直覆蓋。擊倒改由 QueueKnockedOut 排入。
	 */
	void QueueStun(ECombatState StunState, int32 Frames);
	/**
	 * 排入擊倒（HP 歸零或出界），與硬直同樣延後到同幀雙方都評估完才套用，同幀雙方落敗才沒有勝方。
	 * 擊倒優先於同幀任何硬直；同幀已排入擊倒時保留先排入的成因。
	 */
	void QueueKnockedOut(EFightingKnockOutCause Cause);
	/**
	 * 每幀戰鬥結算點呼叫：依目前站立的地面判斷是否出界，成立就排入擊倒（成因 RingOut）。
	 * 離地軌跡期間（含落下與落地分開完成前）不算站穩；地面是否為戰鬥區域以 ArenaFloor Actor Tag 判定。
	 * 沒有有效對手時（例如開場防呆中止、CPU 尚未生成）不判定。
	 */
	void QueueRingOutIfOutsideArena();
	/** 只在同幀候選都結算後消耗已排入的硬直或擊倒。 */
	void ApplyPendingStun();
	/**
	 * 落敗終態進入點：清硬直計時器、以淡出釋放原攻擊與反應、停止主動移動，記錄成因並轉移到 KnockedOut（Log 原因欄即成因），
	 * 播 EndLost Montage（資產已關閉 Auto Blend Out，停在最後一幀）；Montage 缺失只記 Warning，狀態仍成立。
	 * 不改生命值；出界方留在著地處，空中到期敗方中止離地驅動後保留重力，站穩才分開與恢復互擋。
	 */
	void BeginKnockedOut(EFightingKnockOutCause Cause);
	/** 對手擊倒後的勝利進入點：清硬直計時器與反應播放，轉移到 Victory 並播 EndWin Montage；Reason 供 Log。 */
	void EnterVictory(const TCHAR* Reason);
	/** 同幀雙方候選與待套用擊倒都處理完後，依對手是否 KnockedOut 決定是否立即 Victory；攻擊中則清預約、等收尾。 */
	void ResolveMatchOutcome();

	/** 可行動時刻的狀態判定：回到 Neutral／Defending 才算，攻擊方需完整收尾（含淡出），受擊方需硬直到期。 */
	bool IsActionableForFrameAdvantage() const;

	/** 目前攻擊期間的剩餘遊戲秒數（含淡出）；不在攻擊中為 0。依 Montage 長度與目前播放位置換算。 */
	float GetAttackRemainingSeconds() const;

	/** 合法命中或防禦命中後記錄分類與交換；由 TryApplyHit 在套用硬直前呼叫，此時受擊方仍是命中當下的狀態。 */
	EFightingHitClassification RecordExchangeHit(AFightingCharacter* Target, bool bGuard);

	/** post-actor-tick 收尾後檢查本角色為攻擊方的交換；任一方可行動就定案並寫入雙方結果與 Log。 */
	void UpdateFrameAdvantage();
	/** 以反應播放槽播放結束 Montage（EndPlay 會停止）；無 AnimInstance 或播放失敗只記 Warning。 */
	void PlayEndMontage(UAnimMontage* Montage, const TCHAR* Label);
	/** 攻擊中則讓攻擊 instance 以指定 Blend 淡出並釋放攻擊播放（不改狀態）；硬直與擊倒共用。 */
	void StopAttackMontage(const FAlphaBlend& BlendOut);
	/** 有反應／結束播放時以其資產 Blend Out（無資產時用 FallbackBlend）淡出並釋放播放槽（不改狀態）。 */
	void StopReactionMontage(const FAlphaBlend& FallbackBlend);
	/** 停止主動移動：清移動輸入、速度歸零、清衍生角色的推擠意圖；硬直與終態共用。 */
	void HaltActiveMotion();
	/**
	 * 在反應播放槽播放 Montage 並綁定結束回呼；Label（Guard／Hit／KnockedOut／Victory）只供 Log。
	 * 資產或播放者缺失、播放失敗只記 Warning 並回傳 false，呼叫端的狀態不回滾。
	 */
	bool StartReactionMontage(UAnimMontage* Montage, const TCHAR* Label);
	/**
	 * 進入 Hitstun／Blockstun：取消原攻擊與其判定、重播對應反應 Montage、轉移狀態並以 World 遊戲時間計時器倒數。
	 * 再次命中時計時器以新值重新起算、動作從頭重播，不累加；Montage 缺失或播放失敗只記 Warning，硬直照常倒數。
	 */
	void BeginStun(ECombatState StunState, int32 Frames);
	/** 硬直計時到期的唯一解除點：反應仍在播放就以資產 Blend Out 收掉，已播完則角色已停在待機；之後依意圖回到 Neutral 或 Defending。 */
	void HandleStunExpired();
	/** 只釋放反應播放身分與待播硬直，不改戰鬥狀態；供到期、重播與 EndPlay 共用。 */
	void ReleaseReactionPlayback(bool bStopPlayback);
	/** 每幀偵測反應播放者遺失並釋放播放；硬直仍由計時器解除，不會永久鎖定。 */
	void UpdateReaction();

	/** 雙方 Actor、Mesh 與元件完成本幀更新後，處理上次 Montage 進度至本次的 Active。 */
	void HandleWorldPostActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	/** 角色或 Mesh 突然傳送時標記歷史失效，避免把不連續位置當成 sweep。 */
	void HandleRootTransformUpdated(USceneComponent* Component, EUpdateTransformFlags UpdateFlags, ETeleportType Teleport);
	/** 每個 World 時間只擷取一次，供雙方同幀相對運動共用。 */
	void EnsureCombatFrame();
	/** 擷取實際元件端點與 Montage 播放位置；元件缺失保留空 shape。 */
	FCombatFrame CaptureCombatFrame() const;
	/** 先找有效接觸候選；取消與正常結束的待處理截止也在此消耗。 */
	TOptional<FAttackHitCandidate> ProcessFrameAttack();

	/** 以本次播放已確認的進度結算尚未處理的 Active；收尾回呼也必須走同一路徑。 */
	TOptional<FAttackHitCandidate> ProcessAttackProgress(float CurrentMontagePosition);

	/** 成功出招後解析 Active、快照實際 Hitbox 形狀並從起播進度建立基準；設定不支援時安全停止本次新增命中。 */
	void PrepareContinuousHitDetection(float InitialMontagePosition);

	/** 清除只屬於本次 Montage instance 的 Active、形狀與進度快照。 */
	void ResetContinuousHitDetection();

	/** 由本次動畫來源重建尚未套入 Mesh 世界變換的 Hitbox 姿勢，只在出招準備時呼叫。 */
	bool ReconstructAttackPoseLocal(float MontagePosition, FAttackPoseSample& OutSample) const;

	/** 由本次攻擊的姿勢快照取得指定時間球心世界座標與實際縮放半徑。 */
	bool SampleAttackHitbox(float MontagePosition, const FTransform& MeshTransform, FVector& OutCenter, double& OutRadius) const;
	/** 僅用仍屬於原 Mesh 的姿勢快照重建當次攻擊的 Hurtbox。 */
	bool SampleAttackHurtbox(int32 HurtboxIndex, float MontagePosition, const FTransform& MeshTransform, FCombatCapsuleFrame& OutShape) const;
	/** 同一招跨幀按進度重建；首幀以實際進度估起點，起點前用實際待機形狀，換 Mesh 時拒絕舊軌跡。 */
	bool SampleHurtboxAtWorldAlpha(int32 HurtboxIndex, UCapsuleComponent* Hurtbox, float WorldAlpha, FCombatCapsuleFrame& OutShape) const;
	/** 在有限姿勢快照中找出內插區間，超出端點時夾在最近樣本。 */
	bool FindAttackPoseSpan(float MontagePosition, int32& OutLowerIndex, int32& OutUpperIndex, float& OutAlpha) const;

	/** 裁切 Active 後以有界 1／120 秒分段檢查唯一對手的允許 Hurtbox；超過 256 段時整批安全失敗。 */
	TOptional<FAttackHitCandidate> EvaluateAttackInterval(float PreviousMontagePosition, float CurrentMontagePosition);

	/** 連續幾何產生候選後唯一的規則與傷害結算入口；查表失敗不登記命中。 */
	bool TryApplyHit(const FAttackHitCandidate& Candidate);
	/** 成功分類後發布共用接觸事件；防禦與一般命中只改種類，不另算接觸點或傷害。 */
	void PublishCombatFeedback(const FAttackHitCandidate& Candidate, AFightingCharacter* Target, EFightingContactFeedbackKind Kind);

	/** 關閉 ActiveHitbox；正式 Active 結束允許拖尾消散，其餘路徑立即清除。 */
	void DeactivateHitbox(bool bAllowTrailFade = false);

	/** Active 階段開啟中的 Hitbox；Notify 開始時設定、結束或攻擊收尾時清除。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> ActiveHitbox;

	/** 本次攻擊期間已命中的角色；交接與完整收尾皆清除，讓下一招可再命中同一人。 */
	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AFightingCharacter>> HitCharacters;

	/** World 本幀 Actor 更新完成回呼；EndPlay 必須解除，避免 PIE 結束後殘留委派。 */
	FDelegateHandle WorldPostActorTickHandle;
	/** Root Transform 的傳送監聽；EndPlay 解除。 */
	FDelegateHandle RootTransformUpdatedHandle;
	/** 單幀標記不連續位移，下一次處理將重新建立基準。 */
	bool bCombatFrameTeleported = false;
#if !UE_BUILD_SHIPPING
	/** 測試繪圖開關；Shipping 不保留取樣線段。 */
	bool bCollectCombatTrace = false;
	/** 本次判定產生的短線段，只用於除錯繪製。 */
	TArray<FVector> CombatTraceSegments;
#endif
	/** 前一個可用 World 時間的角色實際形狀。 */
	FCombatFrame PreviousCombatFrame;
	/** 本 World 時間的角色實際形狀。 */
	FCombatFrame CurrentCombatFrame;

	/** 本次 Montage 解析出的 Damage Notify Active 區間；不在每幀重掃資產。 */
	TArray<FAttackActiveRange> AttackActiveRanges;

	/** 整段 Montage 最多 256 小段的局部姿勢；不讓本次軌跡讀到中途 Reimport 的新動畫。 */
	TArray<FAttackPoseSample> AttackPoseSamples;
	/** 與姿勢快照同時擷取的四個 Hurtbox 形狀。 */
	FAttackCapsuleShape AttackHurtboxShapes[4];

	/** 建立姿勢快照時使用的骨架網格；播放中替換 Mesh 時停用舊快照。 */
	TWeakObjectPtr<USkeletalMesh> AttackSkeletalMesh;

	/** 本次出招成功時保存的 Hitbox 附掛骨骼與相對形狀，Editor 修改只在下一招生效。 */
	FName AttackHitboxBone = NAME_None;
	FTransform AttackHitboxRelativeTransform = FTransform::Identity;
	double AttackHitboxUnscaledRadius = 0.0;

	/** 已完成處理的 Montage 進度；從成功播放當下建立，不等待 NotifyBegin 才開始保存歷史。 */
	float LastProcessedMontagePosition = 0.0f;

	/** 上次處理進度的遊戲時間與播放速率；用來辨識直接跳段，不能把未播放區間當連續弧線。 */
	float LastProcessedWorldTime = 0.0f;
	float LastObservedMontagePlayRate = 1.0f;

	/** 動畫來源不支援或單次更新超過 256 段後為 true；該次攻擊不再新增命中，只讓既有收尾繼續。 */
	bool bContinuousHitDetectionSuppressed = false;

	/** 取消當下截止後即關閉本次判定，淡出與延遲收尾不得再擴大 Active 範圍。 */
	bool bAttackDetectionClosed = false;
	/** 取消當下原 instance 的截止點，於 World 後段雙方姿勢齊備後處理。 */
	TOptional<float> PendingAttackStopPosition;
	/** 正常結束當下的截止點，避免清理前漏掉最後 Active。 */
	TOptional<float> PendingAttackEndPosition;
	/** 等 World 後段候選結算完成後才清理本次攻擊。 */
	bool bPendingAttackFinish = false;

	/** 最近一次命中時接觸的對手 Hurtbox；只供除錯繪製，弱參照避免延長對手元件生命週期。 */
	TWeakObjectPtr<UCapsuleComponent> LastHitHurtbox;

	/** 最近一次命中的世界時間（秒）；負值代表尚未命中過。 */
	float LastHitTime = -1.0f;

	/** 可重複收尾並回到 Neutral；必要時僅停止自己擁有的 instance，且先使排程中的舊回呼失效。 */
	void FinishAttack(bool bStopPlayback);
	/** 只釋放攻擊播放身分、判定與預約，不改戰鬥狀態；供 FinishAttack 與被命中打斷共用。 */
	void ReleaseAttackPlayback(bool bStopPlayback);

	/** 在面向更新前偵測失效；播放者重建直接收尾，離地（離地軌跡期間除外）或失去對手則請求淡出。 */
	void UpdateAttack();

	/**
	 * 每個 Actor Tick 在 UpdateAttack 之前推進離地軌跡：本次攻擊帶 Airborne Arc 才生效（與打不打人無關），依本次攻擊的素材位置進入離地、沿軌跡移動（先水平、後垂直，
	 * 依實際高度掃掠場地牆；水平撞牆後停在原處，下降途中踩到可站立面即落地），在落地幀收尾；
	 * 攻擊已不存在或落地幀腳下沒有地面時改為自然落下，站穩後分開並恢復互擋。沒有離地段時不做任何事。
	 */
	void UpdateAirborneArc();
	/** 起跳：記錄起點與面向、暫停雙方互擋並切成 Flying，讓 CharacterMovement 不再套用重力。 */
	void BeginAirborneArc();
	/** 依起跳點、起跳面向與對手目前位置計算本幀的預判落點縮放目標；沒有對手或沒有水平距離時為 1。 */
	float ComputeAirborneLandingScaleTarget() const;
	/**
	 * 改由重力落下：空中失去攻擊（受擊、收尾），或落地時段結束時腳下沒有可站立地面（例如越過牆後下方較低）。
	 * 清除水平推進並改為 Falling，互擋維持暫停到站穩；Reason 只供 Log。
	 */
	void AbortAirborneArcDrive(const TCHAR* Reason);
	/** 落地：回到地面移動（不強制回到起跳高度）、依純規則與對手分開，再還原起跳前的 Pawn 回應。 */
	void LandAirborneArc();
	/** 本次攻擊是否受「越過」閘門：帶離地段的無傷害招式（越頂）要越過才能預約、落地分開後站在擂台上才能接招（ADR-0009）。 */
	bool RequiresCrossedGate() const;
	/** 目前站穩的可站立地面 Actor；離地或腳下沒有可站立面時為 nullptr。出界判定與越頂落地後的接招窗口共用。 */
	const AActor* GetStandingFloorActor() const;
	/** 以雙方當下位置取得對手方向（重疊 10 cm 內沿用最後有效方向）；沒有對手或尚無有效方向時回傳 false。 */
	bool TryGetCurrentOpponentDirection(FVector& OutDirection) const;

	/** CharacterMovement 消耗 Montage 位移前只保留世界水平平移；旋轉與升降不改變出招朝向或地面高度。 */
	FTransform ConstrainAttackRootMotion(const FTransform& WorldRootMotion, UCharacterMovementComponent* MovementComponent, float DeltaSeconds);
	/** 淡出開始只停本次 instance 的後續根位移，讓姿勢照 Montage 設定繼續淡出。 */
	void StopCurrentAttackRootMotion();

	/** 以弱參照配合 ID 找回含淡出的原始 instance，禁止保存可能被引擎刪除的裸指標。 */
	TWeakObjectPtr<UAnimInstance> AttackAnimInstance;

	/** 僅識別當次播放，收尾後為 INDEX_NONE；不能用 Montage 資產指標取代。 */
	int32 AttackInstanceId = INDEX_NONE;

	/** 一般起手成功才遞增的序列，包含無 CameraShot 的招式；交接與取消淡出不提前切換身分。 */
	uint64 AttackSequenceSerial = 0;

	/** 進入戰鬥 World 後取得的防禦反應；資產異常時防禦規則仍成立但會記錄 Warning。 */
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category = "Fighting Character|Reaction", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAnimMontage> DefenseMontage;
	/** 進入戰鬥 World 後取得的挨打反應；資產異常時實際扣血仍成立但會記錄 Warning。 */
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category = "Fighting Character|Reaction", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAnimMontage> HitReactionMontage;
	/** 進入戰鬥 World 後取得的擊倒結束動作（AM_EndLost，資產關閉 Auto Blend Out 停在末幀）；缺失只記 Warning，KnockedOut 仍成立。 */
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category = "Fighting Character|Reaction", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAnimMontage> EndLostMontage;
	/** 進入戰鬥 World 後取得的勝利結束動作（AM_EndWin，資產關閉 Auto Blend Out 停在末幀）；缺失只記 Warning，Victory 仍成立。 */
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category = "Fighting Character|Reaction", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAnimMontage> EndWinMontage;
	/** 正在播放的反應（或終態的結束 Montage）持有者；只和 ReactionInstanceId 配對使用。 */
	TWeakObjectPtr<UAnimInstance> ReactionAnimInstance;
	/** 識別本次反應播放，避免舊結束回呼解除新反應。 */
	int32 ReactionInstanceId = INDEX_NONE;
	/** 當前反應或結束 Montage，供播放者遺失時輸出精確診斷與重播時取 Blend Out。 */
	TWeakObjectPtr<UAnimMontage> ActiveReactionMontage;
	/** 唯一真相來源；只能經 SetCombatState 改寫，Editor 只讀觀察。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|State", meta = (AllowPrivateAccess = "true"))
	ECombatState CombatState = ECombatState::Neutral;
	/** 最近一次合法命中的規則結果；Debug 不以目前 Montage 反推歷史。 */
	EFightingReactionType LastResolvedReactionType = EFightingReactionType::None;
	/** 最近一次防禦來源；只在合法 Guard 時非 None。 */
	EFightingDefenseSource LastResolvedDefenseSource = EFightingDefenseSource::None;
	/** 本角色以攻擊方身分進行中、尚未定案的攻防交換的受擊方；無效代表沒有進行中的交換。 */
	TWeakObjectPtr<AFightingCharacter> ExchangeDefender;
	/** 進行中交換的最後一擊是否被防禦；定案時寫入 bOnBlock。 */
	bool bExchangeLastGuard = false;
	/** 進行中交換最後一擊的招式 ID；攻擊方先恢復時本招資料已清空，Log 需要命中當下的值。 */
	int32 ExchangeLastCommandId = 0;
	/** 本角色最近一次以攻擊方身分命中或被防禦的對象（定案後仍保留）；對方據此判斷反打是否為截擊，本角色被打中時清除。 */
	TWeakObjectPtr<AFightingCharacter> RecentExchangeDefender;
	/** 同幀互擊先收集結果時暫存的硬直狀態；Neutral 表示沒有待進入的硬直，結算完雙方候選後才套用。 */
	ECombatState PendingStunState = ECombatState::Neutral;
	/** 與 PendingStunState 配對的設計幀數，命中當下查表取得。 */
	int32 PendingStunFrames = 0;
	/** PendingStunState 為 KnockedOut 時的成因；套用後清回 None。 */
	EFightingKnockOutCause PendingKnockOutCause = EFightingKnockOutCause::None;
	/** 已進入 KnockedOut 的成因；終態不會離開，所以進入後不再改變。 */
	EFightingKnockOutCause KnockOutCause = EFightingKnockOutCause::None;
	/** 硬直計時器；使用 World 遊戲時間，暫停不累計，EndPlay 清除。 */
	FTimerHandle StunTimer;
	/** 每次硬直排程及 Reset 遞增；排程中的舊回呼不得解除新硬直或反應。 */
	uint64 StunGeneration = 0;

	/** 每次成功建立攻擊 instance 後遞增；零保留給無效 request。 */
	uint32 CameraShotActivationSerial = 0;

	/** 建構子建立的生命值元件；MaxHealth 在角色 Blueprint 的 Class Defaults 調整。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Fighting Character|Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UFightingHealthComponent> Health;

	/**
	 * 以骨骼名索引的 Hitbox 球體，建構子依 TndaCommandData::HitboxNames() 建立並附掛 Mesh 對應骨骼。
	 * 元件在 Blueprint Components 樹可見、可調整半徑與位移；碰撞 Profile 為 Hitbox，靜止 NoCollision。
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Fighting Character|Combat", meta = (AllowPrivateAccess = "true"))
	TMap<FName, TObjectPtr<USphereComponent>> Hitboxes;

	/**
	 * 以骨骼名索引的 Hurtbox 膠囊，建構子依 TndaCommandData::HurtboxNames() 建立並附掛 Mesh 對應骨骼。
	 * 碰撞 Profile 為 Hurtbox，常駐 QueryOnly，只與 Hitbox 產生 Overlap。
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Fighting Character|Combat", meta = (AllowPrivateAccess = "true"))
	TMap<FName, TObjectPtr<UCapsuleComponent>> Hurtboxes;

	/** 依目前配對位置刷新方向歷史；無效配對不會建立任意方向。 */
	void RefreshOpponentDirection();

	/** 在一般地面狀態寫入 Actor Yaw；第一次有效面向立即套用，之後依設定速度插值。 */
	void UpdateFacing(float DeltaSeconds);
	/** 依當下雙方位置把 Yaw 直接轉向對手（出招第一幀、設定開啟的自然收招）；無有效對手方向時不動。Reason 只供 Log。 */
	void SnapFacingToOpponent(const TCHAR* Reason);
	/** 起招時保存的本招 FaceOpponentOnEnd；ReleaseAttackPlayback 清除，供自然收招判斷。 */
	bool bFaceOpponentOnEndThisAttack = false;
	/** 挑戰 3「限時血量戰」：可行動時推進待回滿的生命值；非挑戰或未歸零時不做任何事。 */
	void UpdateChallengeRefill(float DeltaSeconds);
	/**
	 * 受擊推拉（Week 08 移植）：開始一次新的推拉，先結束尚未完成的舊推拉。
	 * Distance 為 HitPushX（cm）：正值靠近攻擊者、負值遠離；0 或方向無法決定時維持停止。
	 */
	void InitHitPush(float Distance, const FVector& AttackerLocation);
	/** 每幀沿總位移線性推進並以 Capsule 掃掠；受阻或到達時長即結束。離地軌跡期間直接結束。 */
	void TickHitPush(float DeltaSeconds);
	/** 停止推拉並清除進度；不還原位置。 */
	void EndHitPush();

	/** 由 GameMode 一次建立的唯一弱對手參照；不在角色 Tick 內搜尋或重新配對。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Opponent", meta = (AllowPrivateAccess = "true"))
	TWeakObjectPtr<AFightingCharacter> Opponent;

	/** 最近一次在水平距離大於 10 cm 時取得的對手方向；接近重疊期間保持不變。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Opponent", meta = (AllowPrivateAccess = "true"))
	FVector LastValidOpponentDirection = FVector::ZeroVector;

	/** 區分尚未取得方向與方向值本身，避免用零向量假裝可分類。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Fighting Character|Opponent", meta = (AllowPrivateAccess = "true"))
	bool bHasValidOpponentDirection = false;

	/** 區分 DesiredFacingYaw 的預設值與從有效對手方向取得的實際目標。 */
	bool bHasDesiredFacingYaw = false;

	/** 首次成功寫入面向後才啟用插值，確保配對開場不從任意初始角度慢慢轉身。 */
	bool bHasAppliedFacing = false;
};
