// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "FightingCombatFeedback.h"
#include "FightingFeedbackSettings.generated.h"

class UAnimMontage;
class UNiagaraSystem;
class USoundAttenuation;
class USoundBase;

USTRUCT(BlueprintType)
struct FFightingAttackSound
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<UAnimMontage> Montage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<USoundBase> HitSound;
};

/** 依實際 Montage 選可替換的肢體拖尾；同動作的不同指令共用一筆。 */
USTRUCT(BlueprintType)
struct FFightingAttackTrail
{
	GENERATED_BODY()

	/** 正式攻擊動畫；共用此動畫的連段招式使用同一筆拖尾設定。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<UAnimMontage> Montage;
	/** 可獨立替換的肢體 Ribbon Niagara；缺值只略過此動作的拖尾。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> TrailEffect;
};

USTRUCT(BlueprintType)
struct FFightingFeedbackSelection
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<USoundBase> AttackSound;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<USoundBase> HurtSound;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> HitEffect;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<USoundAttenuation> Attenuation;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float AttackVolume = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float HurtVolume = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float Pitch = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float EffectScale = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float EffectNormalOffset = 0.0f;
};

/** Blueprint 從共用設定挑選著地素材後交回角色播放；位置由正式地板查詢決定。 */
USTRUCT(BlueprintType)
struct FFightingLandingFeedbackSelection
{
	GENERATED_BODY()

	/** 本次接地播放的單段聲音；未設定時只略過聲音。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<USoundBase> Sound;
	/** 接地點的短效塵土素材，可獨立替換。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> DustEffect;
	/** 接地點的擴散環素材，可獨立替換。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> RingEffect;
	/** 聲音於世界接地點播放時採用的距離衰減。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	TObjectPtr<USoundAttenuation> Attenuation;
	/** 本次落地聲的線性音量倍率。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float Volume = 1.0f;
	/** 本次落地聲的固定音高倍率，不跟隨慢動作變化。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float Pitch = 1.0f;
	/** 塵土 Niagara 的整體縮放倍率。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float DustScale = 1.0f;
	/** 擴散環 Niagara 的整體縮放倍率。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback")
	float RingScale = 1.0f;
};

/** GameMode 發布的正式整場音樂時機；Blueprint 僅依此與共用設定選素材。 */
UENUM(BlueprintType)
enum class EFightingBgmCue : uint8
{
	/** 每場首次正式 Fight 的場地循環音樂。 */
	Stage,
	/** 玩家取得第二勝後的勝利循環音樂。 */
	Win,
	/** CPU 取得第二勝後的失敗循環音樂。 */
	Lose,
	/** 1P 殘血（HP ≤ GameMode 的 CrisisHealthRatio）時的危機循環音樂；回到門檻以上或下一回合切回 Stage（crisis-bgm）。 */
	Crisis
};

/** GameMode 已核定的當下播報用途；結果只會選一種。 */
UENUM(BlueprintType)
enum class EFightingAnnouncementCue : uint8
{
	Round1, Round2, Round3, Round4, Round5,
	Ready, Fight, Draw, RingOut, TimeUp, KO
};

/** Blueprint 從共用 DA 交回的 2D 播報素材。 */
USTRUCT(BlueprintType)
struct FFightingAnnouncementSelection
{
	GENERATED_BODY()
	/** 此次播報的 2D 語音；缺值時略過並只警告一次。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|Announcement")
	TObjectPtr<USoundBase> Sound;
	/** 播報專用音量倍率，不影響 BGM。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|Announcement")
	float Volume = 1.0f;
	/** 播報固定音高，不跟隨遊戲時間倍率。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|Announcement")
	float Pitch = 1.0f;
};

/** Controller 從共用 DA 取得的 2D UI 短音與固定播放參數。 */
USTRUCT(BlueprintType)
struct FFightingUiSoundSelection
{
	GENERATED_BODY()
	/** 此次成功操作的音效；缺值只略過聲音。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|UI")
	TObjectPtr<USoundBase> Sound;
	/** 獨立 UI 音量倍率。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|UI")
	float Volume = 1.0f;
	/** 不隨遊戲時間倍率變動的音高。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|UI")
	float Pitch = 1.0f;
};

/** Blueprint 從共用 DA 交回的 BGM 素材與真實時間淡化參數。 */
USTRUCT(BlueprintType)
struct FFightingBgmSelection
{
	GENERATED_BODY()
	/** 本次 2D 循環音樂；缺值時保留現有音軌並警告。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|BGM")
	TObjectPtr<USoundBase> Sound;
	/** 獨立 BGM 音量倍率。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|BGM")
	float Volume = 1.0f;
	/** Audio Mixer 使用的真實秒淡化時長；正式預設一秒。 */
	UPROPERTY(BlueprintReadOnly, Category = "Feedback|BGM")
	float FadeSeconds = 1.0f;
};

/** PLAYER／CPU 與後續 BGM、播報、UI 共用的可替換表現設定。 */
UCLASS(BlueprintType)
class TNDAFIGHTER_API UFightingFeedbackSettings : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 由 Blueprint 的正式事件圖依 Hit／Block 選獨立素材；招式 ID 共用 Montage 時自然使用相同聲音。 */
	UFUNCTION(BlueprintPure, Category = "Feedback")
	FFightingFeedbackSelection ResolveHitFeedback(const FFightingCombatFeedback& Feedback) const;
	/** Player／CPU Blueprint 於正式著地事件中取材；數值可在同一份 DA 調整。 */
	UFUNCTION(BlueprintPure, Category = "Feedback|Landing")
	FFightingLandingFeedbackSelection ResolveLandingFeedback() const;
	/** GameMode Blueprint 依正式 Match 時機挑選 stage／win／lose 與淡化設定。 */
	UFUNCTION(BlueprintPure, Category = "Feedback|BGM")
	FFightingBgmSelection ResolveBgmCue(EFightingBgmCue Cue) const;
	/** GameMode Blueprint 按正式提示／結果用途選單一語音。 */
	UFUNCTION(BlueprintPure, Category = "Feedback|Announcement")
	FFightingAnnouncementSelection ResolveAnnouncementCue(EFightingAnnouncementCue Cue) const;
	/** Controller 只在成功操作後取 click，訊息框加入 viewport 後取 pop。 */
	FFightingUiSoundSelection ResolveUiSound(bool bPopup) const;
	/** Blueprint 依當次 Montage 查拖尾；未設定回 nullptr，不修改戰鬥流程。 */
	UFUNCTION(BlueprintPure, Category = "Feedback|Trail")
	UNiagaraSystem* FindAttackTrail(const UAnimMontage* Montage) const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action")
	TArray<FFightingAttackSound> AttackSounds;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action")
	TObjectPtr<USoundBase> HurtSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action")
	TObjectPtr<UNiagaraSystem> HitEffect;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action")
	TObjectPtr<USoundAttenuation> ActionAttenuation;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action", meta = (ClampMin = "0"))
	float ActionVolume = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action", meta = (ClampMin = "0"))
	float HurtVolume = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action", meta = (ClampMin = "0.01"))
	float ActionPitch = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action", meta = (ClampMin = "0.01"))
	float HitEffectScale = 1.0f;
	/** Hurtbox 表面可能仍在角色可見 Mesh 內；只將粒子中心沿表面法線推出。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Action", meta = (ClampMin = "0"))
	float HitEffectNormalOffset = 22.0f;
	/** 防禦接觸聲逐 Montage 對應，可先引用相同原檔，之後獨立替換。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Block")
	TArray<FFightingAttackSound> BlockSounds;
	/** 冷色火花獨立於一般命中特效，色彩與粒子壽命在此 Niagara 資產調整。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Block")
	TObjectPtr<UNiagaraSystem> BlockEffect;
	/** 三種正式攻擊的拖尾可各自替換；現階段可共用同一份既有 Niagara 複本。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Trail")
	TArray<FFightingAttackTrail> AttackTrails;
	/** 附掛在對應 Hitbox 的相對縮放；色彩與粒子壽命在 Niagara 複本調整。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Trail", meta = (ClampMin = "0.01"))
	float TrailScale = 1.0f;
	/** 防禦接觸聲的相對音量；不影響一般命中及正式防禦規則。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Block", meta = (ClampMin = "0"))
	float BlockVolume = 0.6f;
	/** 防禦接觸聲的播放音高；不跟隨全域時間倍率。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Block", meta = (ClampMin = "0.01"))
	float BlockPitch = 0.85f;
	/** 防禦火花以相同接觸點生成，但預設縮成一般命中的六成。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Block", meta = (ClampMin = "0.01"))
	float BlockEffectScale = 0.6f;
	/** 防禦火花沿接觸法線推出，避免被角色 Mesh 遮住。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Block", meta = (ClampMin = "0"))
	float BlockEffectNormalOffset = 16.0f;
	/** 越頂首次實際著地的 3D 聲源；保留原始音檔於 RawContent。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing")
	TObjectPtr<USoundBase> LandingSound;
	/** 短促地面塵土；缺值不影響著地規則及其他表現。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing")
	TObjectPtr<UNiagaraSystem> LandingDustEffect;
	/** 地面擴散環，可與塵土獨立替換。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing")
	TObjectPtr<UNiagaraSystem> LandingRingEffect;
	/** 與動作聲共用 3D 衰減資產，落地點可獨立換一份。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing")
	TObjectPtr<USoundAttenuation> LandingAttenuation;
	/** 落地聲音量，不改戰鬥／出界規則。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing", meta = (ClampMin = "0"))
	float LandingVolume = 1.0f;
	/** 落地聲固定音高，不隨遊戲時間倍率變調。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing", meta = (ClampMin = "0.01"))
	float LandingPitch = 1.0f;
	/** 地面塵土佔位效果的整體尺寸。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing", meta = (ClampMin = "0.01"))
	float LandingDustScale = 1.0f;
	/** 地面擴散環佔位效果的整體尺寸。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Landing", meta = (ClampMin = "0.01"))
	float LandingRingScale = 1.0f;
	/** 每場第一次 Fight 從頭播放的 2D 循環場地音樂；Round Reset 不重播。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|BGM")
	TObjectPtr<USoundBase> StageBgm;
	/** 玩家取得第二勝時交叉淡化至此 2D 循環音樂。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|BGM")
	TObjectPtr<USoundBase> WinBgm;
	/** CPU 取得第二勝時交叉淡化至此 2D 循環音樂。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|BGM")
	TObjectPtr<USoundBase> LoseBgm;
	/** 1P 殘血時交叉淡化至此 2D 循環危機音樂；未設定時沿用既有的缺素材警告並略過（crisis-bgm）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|BGM")
	TObjectPtr<USoundBase> CrisisBgm;
	/** 整場切換與 Match Reset 淡化的真實秒數；預設一秒。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|BGM", meta = (ClampMin = "0.01"))
	float BgmFadeSeconds = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Volume", meta = (ClampMin = "0"))
	float BgmVolume = 1.0f;
	/** 依正式顯示回合號取 ROUND 語音；第四／第五筆只預留。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement")
	TArray<TObjectPtr<USoundBase>> RoundAnnouncements;
	/** READY 提示時播放的語音。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement")
	TObjectPtr<USoundBase> ReadyAnnouncement;
	/** Fight 開始時播放的語音。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement")
	TObjectPtr<USoundBase> FightAnnouncement;
	/** 平手結果使用的語音，優先於同幀其他結果。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement")
	TObjectPtr<USoundBase> DrawAnnouncement;
	/** 出界結果使用的語音。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement")
	TObjectPtr<USoundBase> RingOutAnnouncement;
	/** 時間結束結果使用的語音。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement")
	TObjectPtr<USoundBase> TimeUpAnnouncement;
	/** 擊倒結果使用的語音。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement")
	TObjectPtr<USoundBase> KoAnnouncement;
	/** 播報共用音量倍率，可與 BGM 分開調整。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Volume", meta = (ClampMin = "0"))
	float AnnouncementVolume = 1.0f;
	/** 播報共用固定音高，避免時間倍率使語音變調。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Announcement", meta = (ClampMin = "0.01"))
	float AnnouncementPitch = 1.0f;
	/** 三個既有按鈕成功受理時共用的 click。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|UI")
	TObjectPtr<USoundBase> UiClickSound;
	/** 共用訊息框成功顯示時播放的 pop。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|UI")
	TObjectPtr<USoundBase> UiPopSound;
	/** UI 短音固定音高，與暫停及時間倍率無關。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|UI", meta = (ClampMin = "0.01"))
	float UiPitch = 1.0f;
	/** UI 專用音量組，不改 BGM 或戰鬥聲。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback|Volume", meta = (ClampMin = "0"))
	float UiVolume = 1.0f;
};
