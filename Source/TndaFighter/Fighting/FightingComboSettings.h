// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "FightingComboSettings.generated.h"

/** 套用連段遞減與破招加成後，非整數傷害轉回整數生命值的方式。 */
UENUM(BlueprintType)
enum class EFightingDamageRounding : uint8
{
	/** 四捨五入（.5 進位）；預設值，結果最接近設計倍率。 */
	Round UMETA(DisplayName = "Round"),
	/** 無條件捨去；遞減感較強，搭配「至少扣 1」避免後段變 0。 */
	Floor UMETA(DisplayName = "Floor"),
	/** 無條件進位；遞減感較弱，對連段方較有利。 */
	Ceil UMETA(DisplayName = "Ceil")
};

/**
 * Week 12 連段傷害遞減與破招獎勵的企劃參數（第十七週實作測驗 combo-scaling-counter 原樣移植）。
 *
 * 位置：Editor 的 Project Settings > Game > Tnda Combo Tuning；修改後由 DefaultConfig 寫回
 * `Config/DefaultGame.ini` 的 `[/Script/TndaFighter.FightingComboSettings]` 區段，需一併 commit。
 *
 * 生效時機：角色在每次命中結算（`AFightingCharacter::TryApplyHit`）時才以 `Get()` 讀取 CDO，
 * 不在 BeginPlay 快取，因此 PIE 進行中在 Project Settings 改值，下一擊立即使用新值，不需重新建置或重開 PIE。
 * 直接用文字編輯器改 ini 則要重開 Editor 才會重新載入。
 *
 * 玩家與 CPU 共用同一份設定；本類別只保存數值，不含任何計算，計算規則見 `AFightingCharacter` 的純函式。
 *
 * 設計值只存在 `DefaultGame.ini`：C++ 成員初始值一律是「中性值」（不遞減、無破招加成），
 * 只在 ini 區段缺失時作為安全備援，讓遊戲回到 Week 11 的原始傷害與硬直，而不是偷偷套用某組寫死的設計數字。
 * 下方註解中的「專案設定值」指目前 ini 保存的數值，調整後以 ini 為準。
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Tnda Combo Tuning"))
class TNDAFIGHTER_API UFightingComboSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** 把設定放在 Project Settings 的 Game 分類，與既有的 Tnda Data Tables 並列。 */
	UFightingComboSettings();

	/** 取得目前生效的設定（CDO）；Project Settings 的修改直接寫入 CDO，因此每次呼叫都是最新值。永不回傳 nullptr。 */
	static const UFightingComboSettings* Get();

	/**
	 * 連段第二擊起，每多一擊倍率減少的量。第 n 擊倍率 = max(下限, 1 − Step × (n − 1))；第一擊固定 100%。
	 * 0 代表不遞減（C++ 中性值）。專案設定值 0.1：第 2 擊 90%、第 3 擊 80%，參考 Street Fighter V 的逐擊遞減。
	 */
	UPROPERTY(Config, EditAnywhere, Category="Combo Scaling", meta=(ClampMin="0.0", ClampMax="1.0", UIMin="0.0", UIMax="1.0"))
	float ComboScalingStep = 0.0f;

	/**
	 * 連段倍率的下限，避免長連段的後段傷害趨近 0。
	 * 與 Step 一起決定遞減曲線；設成 1 等於關閉遞減（C++ 中性值）。專案設定值 0.3（30%）。
	 */
	UPROPERTY(Config, EditAnywhere, Category="Combo Scaling", meta=(ClampMin="0.0", ClampMax="1.0", UIMin="0.0", UIMax="1.0"))
	float ComboScalingFloor = 1.0f;

	/**
	 * 乘上倍率後的小數處理方式。不論選哪一種，原始傷害大於 0 的命中最後至少扣 1；
	 * Damage 表本來就填 0 的命中維持 0（沿用「0 代表命中但不扣血」的資料約定）。
	 * 倍率為 1 時三種方式結果相同，因此 Round 作為初始值不改變任何傷害。
	 */
	UPROPERTY(Config, EditAnywhere, Category="Combo Scaling")
	EFightingDamageRounding DamageRounding = EFightingDamageRounding::Round;

	/**
	 * 破招（CounterHit）命中的傷害倍率，與連段倍率相乘。1 代表無加成（C++ 中性值）。
	 * 專案設定值 1.2（+20%），參考 Street Fighter 6 的 Counter Hit。
	 * 只作用於分類為 CounterHit 的那一擊；截擊（Interrupt）與確反（Punish）依作業規格維持原結果。
	 */
	UPROPERTY(Config, EditAnywhere, Category="Counter Hit", meta=(ClampMin="1.0", UIMin="1.0", UIMax="3.0"))
	float CounterHitDamageMultiplier = 1.0f;

	/**
	 * 破招命中額外增加的受擊硬直，單位設計幀（每秒 60），加在 Damage 表的 Hitstun 之上。0 代表無加成（C++ 中性值）。
	 * 專案設定值 4：一般命中 X 收招後再出 X 差 1 幀接不上，破招 +4 幀後可成立真連段（Week 12 作業以 `tnda.Debug.FrameScenario H1／H2` 驗證；第十七週測驗專案的情境系統已改版，未移植該情境）。
	 * Damage 表 Hitstun 為 0 的招式（只扣血不硬直）不因破招而產生硬直。
	 */
	UPROPERTY(Config, EditAnywhere, Category="Counter Hit", meta=(ClampMin="0", UIMin="0", UIMax="30"))
	int32 CounterHitBonusHitstunFrames = 0;
};
