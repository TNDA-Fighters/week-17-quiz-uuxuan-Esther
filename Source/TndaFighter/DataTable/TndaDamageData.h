// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "TndaDamageData.generated.h"

/** 原生 CSV 的五個資料欄（Title、Damage、Hitstun、Blockstun、HitPushX）；ID 被匯入器消耗為 Row Name，不在此重複宣告。 */
USTRUCT(BlueprintType)
struct TNDAFIGHTER_API FTndaDamageRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 傷害設定的顯示名稱；本週只保存，不新增 HUD。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	FString Title;

	/** 命中時扣除的生命值；必須大於等於 0，0 代表命中但不扣血。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	int32 Damage = 0;

	/** 一般命中後受擊方的受擊硬直，單位設計幀（每秒 60）；0 代表只扣血不硬直（ADR-0005）。
	 * 不加 ClampMin：負值必須由 Reader 驗證明確擋下並提示，Editor 靜默夾成 0 會違反「錯誤資料不靜默變 0」。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	int32 Hitstun = 0;

	/** 防禦命中後受擊方的防禦硬直，單位設計幀（每秒 60）；0 代表防住但不硬直。負值同樣由 Reader 驗證擋下。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	int32 Blockstun = 0;

	/** 一般命中後沿水平方向推動受擊者的距離（cm）。負值遠離攻擊者、正值靠近、0 不推；格擋不推（hit-push-shake）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	float HitPushX = 0.0f;
};

/** 整理後的單筆傷害設定副本；命中當下由角色取得，不依賴原始 Row 或匯入器。 */
USTRUCT(BlueprintType)
struct TNDAFIGHTER_API FTndaDamage
{
	GENERATED_BODY()

	/** 從原生 Row Name 解析的 int32，與 Command 的 Damage 欄以整數比對。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Damage")
	int32 Id = 0;

	/** 保留作者設定的顯示名稱。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Damage")
	FString Title;

	/** 本次查表取得的扣血量快照。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Damage")
	int32 Damage = 0;

	/** 本次查表取得的受擊硬直設計幀；命中當下換算成秒啟動 World 計時器。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Damage")
	int32 Hitstun = 0;

	/** 本次查表取得的防禦硬直設計幀。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Damage")
	int32 Blockstun = 0;

	/** 本次查表取得的推拉距離快照（cm），語意同 Row。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Damage")
	float HitPushX = 0.0f;
};
