// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UDataTable;
class UAnimMontage;
struct FTndaCommand;

/** Link 連接安全檢查供所有組態共用；CSV 與詳細資產檢查僅編入 Editor，不代替 Reimport。 */
namespace TndaCommandValidation
{
	/** 整表拒絕未知 ID、自接、循環、相鄰同 Montage 及指向無傷害招式的 Link；只追加定位到 Link 的錯誤，不修復資料。沒有起手資格又無人接入的招式只記 Warning。 */
	void ValidateLinks(TConstArrayView<FTndaCommand> Commands, TArray<FString>& OutErrors);
	/**
	 * 所有組態驗證 Notify 的唯一性、有限時間與嚴格順序；錯誤附 Row 與資產路徑。
	 * bNoDamage 為列資料宣告的招式種類（Hitbox 與 Hurtboxes 同時留空）；Montage 的 Notify 種類與它不符時以 Field=Notify 報錯。
	 * bRowHasLink 為列是否填了 Link：無傷害招式的列 Link 與 Montage 的三種 Link Notify 必須同時存在或同時省略，否則以 Field=Link 報錯（ADR-0009）。
	 */
	bool ValidateTiming(const UAnimMontage* Montage, FName RowName, bool bNoDamage, bool bRowHasLink, TArray<FString>& OutErrors);

#if WITH_EDITOR
	/**
	 * 以共用 CSV 來源檢查套用 Command 十二欄契約，另檢查 Priority、PlayRate、CameraShot 與 Damage ID 原文；避免原生略過列／數字轉換掩蓋錯誤。
	 * Hitbox 與 Hurtboxes 同時留空的無傷害列，Damage 原文必須也是空白。
	 */
	void ValidateSource(const UDataTable* Table, TArray<FString>& OutErrors);

	/** 檢查唯一 DefaultSlot、單次 Sequence 片段（可裁切前後段）、Skeleton、長度與符合 bNoDamage／bRowHasLink 的必要 Notify；只追加錯誤、不修復資產。 */
	void ValidateMontage(const UAnimMontage* Montage, FName RowName, bool bNoDamage, bool bRowHasLink, TArray<FString>& OutErrors);
#endif
}
