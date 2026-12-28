// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "DataTable/TndaDamageData.h"
#include "DataTable/TndaDataTableReader.h"
#include "TndaDamageReader.generated.h"

class UGameInstance;

/** Damage 表專用整理器，將 Row Name 解析為數值 ID 並提供命中當下的查表入口。 */
UCLASS()
class TNDAFIGHTER_API UTndaDamageReader : public UTndaDataTableReader
{
	GENERATED_BODY()

public:
	/**
	 * 命中當下的共用查表入口；每次經所屬 GameInstance 的管理者取得目前已準備的 Damage 表。
	 * 輸出獨立副本；管理者、表格或指定 ID 不存在時清空輸出並回傳 false，呼叫端不得沿用舊值。
	 */
	static bool TryGetDamage(UGameInstance* GameInstance, int32 DamageId, FTndaDamage& OutDamage);

	/** 供跨表檢查確認指定 ID 是否存在於已整理資料；只在本 Reader 已成功 Prepare 後有意義。 */
	bool ContainsDamageId(int32 DamageId) const { return Damages.Contains(DamageId); }

	/** 走訪全部 Row，解析數值 ID 並檢查 Damage／Hitstun／Blockstun 都不為負；Editor 另檢查正式 CSV 五欄原文，任一錯誤不發佈部分快取。 */
	virtual bool Prepare(const UDataTable* Table, TArray<FString>& OutErrors) override;

	/** 清除 Row 副本與整理後的傷害設定；不修改呼叫者已取得的副本。 */
	virtual void Reset() override;

private:
	/** 以數值 ID 為鍵的整理結果；有效版本才由管理者提供查詢。 */
	UPROPERTY(Transient)
	TMap<int32, FTndaDamage> Damages;
};
