// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#if WITH_EDITOR
#include "CoreMinimal.h"

class UDataTable;

/** 各表共用的 Editor 正式 CSV 來源檢查；不代替原生 Reimport，也不在遊戲組態編入檔案讀取。 */
namespace TndaDataTableValidation
{
	/**
	 * 每一資料列的專用欄位檢查回呼。Cells 已保證欄數與 Columns 相同且 ID 欄已另外檢查；
	 * Error(Field, Reason) 會自動帶入 CSV 路徑與該列的 Record 編號。
	 */
	using FRowValidator = TFunctionRef<void(const TArray<const TCHAR*>& Cells, const TFunctionRef<void(const TCHAR*, const FString&)>& Error)>;

	/**
	 * 從 AssetImportData 以共享讀取取得已儲存的正式 CSV，允許試算表保持開啟；只檢查來源格式，不修改資產。
	 * 共用部分檢查來源可讀、ImportKeyField=ID、引號語法、表頭欄名與順序、每列欄數，以及第一欄 ID 的標準寫法與唯一性；
	 * Columns 第一欄必須是 ID，其餘欄位交由 RowValidator 依各表契約檢查。
	 */
	void ValidateCsvSource(const UDataTable* Table, const TArray<FString>& Columns, FRowValidator RowValidator, TArray<FString>& OutErrors);
}
#endif
