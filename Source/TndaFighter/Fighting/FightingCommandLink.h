// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Curves/RichCurve.h"
#include "FightingCommandLink.generated.h"

class UAnimMontage;

/** 共用語意入口的結果；已預約不代表已播放下一招。 */
UENUM(BlueprintType)
enum class EFightingCommandResult : uint8
{
	Rejected,
	Buffered,
	Started
};

/** 當次攻擊的素材時間階段；Idle 不屬於攻擊。 */
UENUM(BlueprintType)
enum class EFightingAttackPhase : uint8
{
	Idle,
	Startup,
	Active,
	Link,
	Recovery
};

/**
 * 起招時由 Montage 通知準備的秒數快照；不從 Tick 累加幀，也不以相對幀數驅動。
 * 兩個獨立事實分開保存（ADR-0008）：
 * - 打不打人：有 Damage Notify 的是有傷害招式，另須三種 Link Notify 各一，劃分四階段；沒有 Damage 的是無傷害招式，
 *   出招到落地為 Startup。無傷害招式的三種 Link Notify 要嘛全無（落地即 Recovery，不開放預約或接招，ADR-0006），
 *   要嘛三個齊備（落地起為 Link 階段、Disable 起為 Recovery，可預約與接招，ADR-0009）。
 * - 有沒有離地段：由 Airborne Arc 標記決定，另外快照軌跡參數，供角色接管位移。
 * 兩者的組合限制（目前只有無傷害招式能、且必須帶離地段；帶 Link 標記時 Preorder 不早於起跳、Enable 不早於落地）
 * 由 ReadMontage 明確檢查。
 */
struct FFightingAttackTiming
{
	/**
	 * 讀取實際素材位置並完整列錯；失敗清空輸出，Editor 與遊戲共用。
	 * 沒有 Damage Notify 才是無傷害招式，此時三種 Link Notify 必須全無或各恰有一個；有傷害招式四者各須恰有一個
	 *（沒有 Damage 也沒有離地段、卻有 Link Notify 的 Montage 視為漏放 Damage 的有傷害招式，依此報缺漏）。
	 * Airborne Arc 至多一段，參數須有限且不小於 0。
	 * 目前限制：無傷害招式必須恰有一段 Airborne Arc（它是 Startup 的終點），有傷害招式不得帶 Airborne Arc；
	 * 無傷害招式帶 Link 標記時，Preorder 不得早於起跳、Enable 不得早於落地（落地前不可能接招）。
	 */
	static bool ReadMontage(const UAnimMontage* Montage, FFightingAttackTiming& OutTiming, TArray<FString>& OutErrors);
	/** 素材秒數；起點包含在可預約範圍，負值表示尚未準備。 */
	float Preorder = -1.0f;
	/** Damage 半開區間的起點，可開啟命中判定。 */
	float DamageBegin = -1.0f;
	/** Damage 半開區間的終點；到達後關閉 Hitbox 並進入 Link 階段。 */
	float DamageEnd = -1.0f;
	/** Link 階段中可立即銜接下一招的起點。 */
	float Enable = -1.0f;
	/** 預約與接招的共同終點；到達後清 Buffer 並進入 Recovery。 */
	float Disable = -1.0f;
	/** Montage 完整素材長度，必須大於最後一個標記。 */
	float Length = 0.0f;
	// 以下欄位接在 Length 之後：既有測試以位置順序聚合初始化前六個欄位，插在前面會讓它們錯位。
	/** 起跳素材秒數（Airborne Arc 起點）；沒有離地段時維持 -1。 */
	float AirborneBegin = -1.0f;
	/** 落地素材秒數（Airborne Arc 終點）；無傷害招式到達後進入 Recovery。沒有離地段時維持 -1。 */
	float AirborneEnd = -1.0f;
	/** 起招時快照的離地水平距離（公分）；沒有離地段時為 0。 */
	float AirborneDistanceCm = 0.0f;
	/** 起招時快照的拋物線頂點高度（公分）；沒有離地段時為 0。 */
	float AirborneApexHeightCm = 0.0f;
	/** 起招時快照的高度形狀（進度 0～1 → 頂點高度比例）；沒有 Key 表示對稱拋物線。 */
	FRichCurve AirborneHeightCurve;
	/** 起招時快照的水平進度形狀（進度 0～1 → 水平距離比例）；沒有 Key 表示等速。 */
	FRichCurve AirborneProgressCurve;
	/** 沒有 Damage Notify；true 時 DamageBegin／DamageEnd 維持 -1，三種 Link 標記依 bHasLinkMarkers 決定。 */
	bool bNoDamage = false;
	/** 恰有一段 Airborne Arc；與 bNoDamage 各自由 Notify 讀出，不互相推斷。 */
	bool bHasAirborne = false;
	/** 三種 Link Notify 各恰有一個；有傷害招式必為 true，無傷害招式可為 false（不接招）或 true（落地後接招）。 */
	bool bHasLinkMarkers = false;

	/** 是否為無傷害招式的時間資料；讀取失敗的空白資料回傳 false。 */
	bool IsNoDamage() const { return bNoDamage; }
	/** 是否帶離地段；角色據此接管位移，與招式打不打人無關。讀取失敗的空白資料回傳 false。 */
	bool HasAirborne() const { return bHasAirborne; }
	/** 是否帶三種 Link 標記；無傷害招式只有帶標記時才有 Link 階段與窗口。讀取失敗的空白資料回傳 false。 */
	bool HasLinkMarkers() const { return bHasLinkMarkers; }
	/**
	 * 離地進度 Alpha（0 起跳～1 落地，超出範圍會夾住）時，相對起跳點的目標位移：X 為沿起跳面向的水平公分，Y 為高度公分。
	 * 依快照的曲線計算，曲線留空時分別為等速與對稱拋物線；角色每幀以它決定掃掠目標，不受素材動畫影響。
	 */
	FVector2D AirborneArcAt(float Alpha) const;

	/**
	 * 邊界容差（秒）：素材位置距標記不到此值即視為已到達。標記多半落在 k/60，固定 60Hz 步進時位置只差浮點誤差，
	 * 精確比較會讓事件晚一幀；取與引擎 Notify 觸發偏移相同的 1e-4 秒，遠小於一幀。所有窗口與 Active 區間共用。
	 */
	static constexpr float BoundaryTolerance = UE_KINDA_SMALL_NUMBER;
	/** 位置加上邊界容差後的比較用位置。 */
	static float Reached(float Position) { return Position + BoundaryTolerance; }

	/**
	 * 有限、唯一且嚴格遞增的時間資料才可用於窗口：有傷害招式檢查四個攻擊標記；有離地段時另要求
	 * 0 <= AirborneBegin < AirborneEnd < Length 且軌跡參數有限、不小於 0；無傷害招式必須有離地段。
	 * 無傷害招式帶 Link 標記時另要求 AirborneBegin <= Preorder < Enable < Disable < Length 且 AirborneEnd <= Enable。
	 */
	bool IsValid() const;
	/**
	 * 所有區間皆包含起點、不包含終點，並先加上 BoundaryTolerance；階段不受 Link 候選是否為空影響。
	 * 無傷害招式：落地前 Startup；帶 Link 標記時落地起 Link、Disable 起 Recovery，否則落地即 Recovery。
	 */
	EFightingAttackPhase PhaseAt(float Position) const;
	/** 僅判斷素材位置（含邊界容差）是否位於 [Preorder, Disable)，不代替角色與候選資格檢查；沒有 Link 標記的無傷害招式恆為 false。 */
	bool CanPreorder(float Position) const;
	/** 僅判斷素材位置（含邊界容差）是否位於 [Enable, Disable)，過窗不補接；沒有 Link 標記的無傷害招式恆為 false。 */
	bool CanLink(float Position) const;
};

/** 單筆語意快照；刻意不保存下一招 ID、Row 或 Montage。 */
struct FFightingCommandBuffer
{
	/** 當次攻擊語意；None 表示沒有預約。 */
	FName Attack;
	/** 按下時的相對方向副本，之後的移動或換邊不改寫。 */
	TArray<int32> Directions;
	/** 受理當下的世界遊戲秒數，暫停時不前進。 */
	double SubmittedAt = 0.0;
	/** 每次寫入或清除推進代次，用來拒絕舊 Timer。 */
	uint64 Generation = 0;
	/** 遊戲時間期限，與素材 PlayRate 無關；到達此值即無效。 */
	static constexpr double Lifetime = 0.5;

	/** 只有有效候選可覆寫；無效輸入也不能讓已過期的舊預約復活。 */
	bool Submit(FName InAttack, const TArray<int32>& InDirections, double Now, bool bValidCandidate);
	/** 語意非空且遊戲時間位於受理後的半開有效期內。 */
	bool IsPending(double Now) const;
	/** 剩餘遊戲秒數；空白或失效預約回傳零，不改變 Buffer。 */
	double Remaining(double Now) const;
	/** 清除仍推進代次，使已排程的舊 Timer 永久失效。 */
	void Clear();
	/** Timer 可能晚到或提前；須同時確認代次與遊戲時間期限。 */
	void Expire(uint64 ExpectedGeneration, double Now);
};
