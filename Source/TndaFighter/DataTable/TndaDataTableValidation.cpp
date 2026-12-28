// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaDataTableValidation.h"

// 來源 CSV 的詳細合理性檢查只編入 Editor；打包遊戲不需要部署 CSV 或 Editor API。
#if WITH_EDITOR
#include "DataTable/TndaCommandData.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/DataTable.h"
#include "Misc/FileHelper.h"
#include "Serialization/Csv/CsvParser.h"

void TndaDataTableValidation::ValidateCsvSource(const UDataTable* Table, const TArray<FString>& Columns, FRowValidator RowValidator, TArray<FString>& OutErrors)
{
	// 1. 沿用 DataTable 的匯入來源，檢查磁碟原文而非已轉型的 Row；原生匯入可能略過重複 ID，
	// 只看 RowMap 無法還原這些錯誤。此流程只驗證，不會 Reimport 或將 CSV 內容套用到快取。
	const FString Source = IsValid(Table) && Table->AssetImportData ? Table->AssetImportData->GetFirstFilename() : FString();
	const auto Error = [&OutErrors, &Source](int32 Record, const TCHAR* Field, const FString& Reason)
	{
		OutErrors.Add(FString::Printf(TEXT("CSV=%s Record=%d Field=%s: %s"), *Source, Record, Field, *Reason));
	};
	FString Text;
	// 試算表會保持 CSV 的寫入控制代碼；允許共享寫入，才能讀取磁碟上已儲存的內容。
	if (Source.IsEmpty() || !FFileHelper::LoadFileToString(Text, *Source, FFileHelper::EHashOptions::None, FILEREAD_AllowWrite))
	{
		Error(0, TEXT("Source"), TEXT("AssetImportData 必須指向可讀取的正式 CSV。"));
		return;
	}
	// ID 必須明確作為 Row Name 的來源，否則原生匯入的鍵值可能與識別及排序依據不同。
	if (!Table->ImportKeyField.Equals(TEXT("ID"), ESearchCase::CaseSensitive))
	{
		Error(0, TEXT("ImportKeyField"), TEXT("必須明確設為 ID。"));
	}
	// 2. FCsvParser 沒有錯誤清單，先用狀態掃描檢查引號語法：bQuoted 代表引用欄位內，
	// bCellStart 代表允許開啟引用的位置，bClosedQuote 則限制閉引號後只能接分隔符或檔尾。
	bool bQuoted = false;
	bool bCellStart = true;
	bool bClosedQuote = false;
	int32 Record = 1;
	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		const TCHAR C = Text[Index];
		if (bQuoted)
		{
			// 引用欄位內的逗號與換行都是內容；連續兩個雙引號表示一個文字引號，需一起略過。
			// 因此 Record 計算的是 CSV 邏輯紀錄，不會把 Title 內換行算成新的一列。
			if (C == TCHAR('"'))
			{
				if (Index + 1 < Text.Len() && Text[Index + 1] == TCHAR('"')) { ++Index; }
				else { bQuoted = false; bClosedQuote = true; }
			}
			continue;
		}
		if (C == TCHAR(',') || C == TCHAR('\n') || C == TCHAR('\r'))
		{
			// 只在引用欄位外重設儲存格邊界；CRLF 僅在 LF 加一次，單獨 CR 也能結束一筆紀錄。
			bCellStart = true;
			bClosedQuote = false;
			if (C == TCHAR('\n') || (C == TCHAR('\r') && (Index + 1 == Text.Len() || Text[Index + 1] != TCHAR('\n')))) { ++Record; }
		}
		else if (C == TCHAR('"') && bCellStart)
		{
			bQuoted = true;
			bCellStart = false;
		}
		else
		{
			if (C == TCHAR('"') || bClosedQuote) { Error(Record, TEXT("CSV"), TEXT("引號或引用儲存格後的字元格式錯誤。")); }
			bCellStart = false;
			bClosedQuote = false;
		}
	}
	if (bQuoted) { Error(Record, TEXT("CSV"), TEXT("引用儲存格缺少結束引號。")); }

	// 3. 再由原生 parser 處理欄位拆分與解除引用，確認欄名、大小寫及順序完全符合各表的匯入契約。
	// 欄數不符就無法安全按固定索引讀值，因此表頭欄數錯誤直接返回，資料列欄數錯誤則略過該列繼續列錯。
	const FCsvParser Parser(Text);
	const auto& Records = Parser.GetRows();
	const FString ColumnList = FString::Join(Columns, TEXT(","));
	if (Records.IsEmpty() || Records[0].Num() != Columns.Num())
	{
		Error(1, TEXT("Header"), FString::Printf(TEXT("必須為 %s 共 %d 欄。"), *ColumnList, Columns.Num()));
		return;
	}
	for (int32 Column = 0; Column < Columns.Num(); ++Column)
	{
		if (!Columns[Column].Equals(Records[0][Column], ESearchCase::CaseSensitive)) { Error(1, *Columns[Column], TEXT("欄名或欄位順序錯誤。")); }
	}
	// 4. 對原始紀錄逐列檢查 ID 唯一性與各表欄位；表頭是 Record=1，所以錯誤位置使用 Row+1。
	TSet<int32> Ids;
	for (int32 Row = 1; Row < Records.Num(); ++Row)
	{
		const auto& Cells = Records[Row];
		if (Cells.Num() != Columns.Num())
		{
			Error(Row + 1, TEXT("CSV"), FString::Printf(TEXT("每列必須恰有 %d 欄（%s），含逗號的欄位必須以引號包住。"), Columns.Num(), *ColumnList));
			continue;
		}
		int32 Id = 0;
		if (!TndaCommandData::ParseInteger(Cells[0], Id, true)) { Error(Row + 1, TEXT("ID"), TEXT("原始 ID 非標準 int32 十進位整數。")); }
		else if (Ids.Contains(Id)) { Error(Row + 1, TEXT("ID"), FString::Printf(TEXT("原始 ID %d 重複；原生匯入可能已略過此列。"), Id)); }
		else { Ids.Add(Id); }
		// 其餘欄位的數值格式由各表自行定義；回呼只需回報欄位與原因，位置資訊在此統一補上。
		const int32 RecordNumber = Row + 1;
		RowValidator(Cells, [&Error, RecordNumber](const TCHAR* Field, const FString& Reason) { Error(RecordNumber, Field, Reason); });
	}
}
#endif
