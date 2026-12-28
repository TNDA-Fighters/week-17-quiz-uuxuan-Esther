// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaDataTableReader.h"
#include "Engine/DataTable.h"

bool UTndaDataTableReader::Prepare(const UDataTable* Table, TArray<FString>& OutErrors)
{
	// 1. 先使舊結果失效，再檢查新來源；Reset 為虛擬函式，Command 等衍生 Reader 也會清掉專用快取。
	// 新來源無效時不會殘留可誤用的上一版資料，錯誤清單則由呼叫端集中管理。
	Reset();
	if (!IsValid(Table) || !Table->GetRowStruct())
	{
#if WITH_EDITOR
		OutErrors.Add(TEXT("Row=* Field=RowStruct: 資料表或 RowStruct 無效。"));
#endif
		return false;
	}

	// 2. 依來源 RowStruct 複製每列的完整結構，而不是保存原表 Row 的裸指標。
	// Reimport 會重建原表記憶體；FInstancedStruct 讓副本具有自己的結構生命週期與反射型別。
	for (const auto& Pair : Table->GetRowMap())
	{
		FInstancedStruct Copy;
		Copy.InitializeAs(Table->GetRowStruct(), Pair.Value);
		Rows.Add(Pair.Key, MoveTemp(Copy));
	}

#if WITH_EDITOR
	if (Rows.IsEmpty())
	{
		OutErrors.Add(TEXT("Row=* Field=Rows: 表格不可為空。"));
	}
#endif
	// 3. Editor 額外提供空表診斷，所有組態仍一致拒絕空結果；成功與否由 Subsystem 決定是否發佈。
	return !Rows.IsEmpty();
}

void UTndaDataTableReader::Reset()
{
	// 清掉容器也會釋放它持有的結構及 UObject 參照；呼叫者先前取得的結構副本不受影響。
	Rows.Reset();
}

bool UTndaDataTableReader::TryGetRowCopy(FName RowName, FInstancedStruct& OutRow) const
{
	// 先清空輸出以免查無資料時誤用舊列；成功時複製結構值，UObject 欄位仍參照相同物件，並非複製資產。
	// 長期保存 OutRow 的呼叫端須自行提供 GC 可追蹤的持有位置，不能靠 Reader 替副本延長參照生命週期。
	OutRow.Reset();
	if (const FInstancedStruct* Row = Rows.Find(RowName))
	{
		OutRow = *Row;
		return true;
	}
	return false;
}
