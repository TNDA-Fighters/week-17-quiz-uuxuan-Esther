// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaDataTableEditorValidation.h"

#if WITH_EDITOR

#include "DataTable/TndaCommandReader.h"
#include "DataTable/TndaDamageReader.h"
#include "DataTable/TndaDataTableReader.h"
#include "DataTable/TndaDataTableSettings.h"
#include "DataTable/TndaDataTableSubsystem.h"
#include "Editor.h"
#include "EditorReimportHandler.h"
#include "Engine/DataTable.h"
#include "Misc/MessageDialog.h"
#include "TndaFighter.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	FDelegateHandle PostReimportHandle;

	void HandlePostReimport(UObject* Asset, bool bSuccess)
	{
		// 1. 只處理登記中的 DataTable；以資產路徑比對，登記的 SoftObjectPtr 在 Editor 啟動後不一定已載入。
		const UDataTable* Table = Cast<UDataTable>(Asset);
		if (!bSuccess || !Table)
		{
			return;
		}
		const TMap<FName, TSoftObjectPtr<UDataTable>>& Registrations = GetDefault<UTndaDataTableSettings>()->Tables;
		const FSoftObjectPath AssetPath(Table);
		bool bRegistered = false;
		for (const auto& Pair : Registrations)
		{
			if (Pair.Value.ToSoftObjectPath() == AssetPath)
			{
				bRegistered = true;
				break;
			}
		}
		if (!bRegistered)
		{
			return;
		}
		// 2. 整份登記一起驗證：Damage 表的 Reimport 也可能讓 Command 的跨表參照失效，只驗單表會漏掉。
		TMap<FName, TArray<FString>> Errors;
		if (TndaDataTableEditorValidation::ValidateTables(Registrations, Errors))
		{
			UE_LOG(LogTndaFighter, Display, TEXT("DataTables Reimport validation passed Asset=%s Tables=%d"), *AssetPath.ToString(), Registrations.Num());
			return;
		}
		// 3. Log 沿用 Subsystem 的格式，Output Log 用同一關鍵字就能搜尋；對話框只提示、不停止 PIE，
		// PIE 執行中時，Subsystem 在下一次查表仍會依既有流程列錯並停止。
		FString Summary;
		for (const auto& Pair : Errors)
		{
			const FString Source = Registrations.FindRef(Pair.Key).ToString();
			UTndaDataTableSubsystem::LogErrors(Pair.Key, Source, Pair.Value);
			Summary += FString::Printf(TEXT("表格：%s\n資料來源：%s\n錯誤數量：%d\n"), *Pair.Key.ToString(), *Source, Pair.Value.Num());
			for (int32 Index = 0; Index < FMath::Min(Pair.Value.Num(), 3); ++Index)
			{
				Summary += FString::Printf(TEXT("%d. %s\n"), Index + 1, *Pair.Value[Index]);
			}
			Summary += TEXT("\n");
		}
		const bool bInPie = GEditor && GEditor->PlayWorld;
		const FText Message = FText::FromString(FString::Printf(
			TEXT("Reimport 後的表格資料驗證失敗。\n\n%s完整錯誤請至 Output Log 搜尋「DataTables TableId=」。\n修正 CSV 後再次 Reimport。%s"),
			*Summary, bInPie ? TEXT("\n\nPIE 執行中：下一次讀取該表時仍會依既有流程停止 PIE。") : TEXT("")));
		FMessageDialog::Open(EAppMsgCategory::Error, EAppMsgType::Ok, Message, FText::FromString(TEXT("資料驗證失敗 — Reimport")));
	}
}

void TndaDataTableEditorValidation::Register()
{
	if (!PostReimportHandle.IsValid())
	{
		PostReimportHandle = FReimportManager::Instance()->OnPostReimport().AddStatic(&HandlePostReimport);
	}
}

void TndaDataTableEditorValidation::Unregister()
{
	if (PostReimportHandle.IsValid())
	{
		FReimportManager::Instance()->OnPostReimport().Remove(PostReimportHandle);
		PostReimportHandle.Reset();
	}
}

bool TndaDataTableEditorValidation::ValidateTables(const TMap<FName, TSoftObjectPtr<UDataTable>>& Tables, TMap<FName, TArray<FString>>& OutErrors)
{
	OutErrors.Reset();
	// 1. 每張表各用一個暫時 Reader 走正式 Prepare；Reader 以 TStrongObjectPtr 保護到函式結束，不進任何 Subsystem。
	TMap<FName, TStrongObjectPtr<UTndaDataTableReader>> Readers;
	for (const auto& Pair : Tables)
	{
		TArray<FString> Errors;
		UDataTable* Table = Pair.Value.LoadSynchronous();
		if (Pair.Key.IsNone() || !IsValid(Table))
		{
			Errors.Add(TEXT("Row=* Field=Registration: 資產無法載入為 DataTable。"));
		}
		else
		{
			TStrongObjectPtr<UTndaDataTableReader> Reader(UTndaDataTableSubsystem::CreateReader(Pair.Key, GetTransientPackage()));
			if (Reader->Prepare(Table, Errors) && Errors.IsEmpty())
			{
				Readers.Add(Pair.Key, Reader);
			}
		}
		if (!Errors.IsEmpty())
		{
			OutErrors.Add(Pair.Key, MoveTemp(Errors));
		}
	}
	// 2. 與 Subsystem 相同：Command 與 Damage 都準備成功才做跨表檢查，缺失歸入 Command 的錯誤。
	const TStrongObjectPtr<UTndaDataTableReader>* CommandEntry = Readers.Find(TEXT("Command"));
	const TStrongObjectPtr<UTndaDataTableReader>* DamageEntry = Readers.Find(TEXT("Damage"));
	const UTndaCommandReader* CommandReader = CommandEntry ? Cast<UTndaCommandReader>(CommandEntry->Get()) : nullptr;
	const UTndaDamageReader* DamageReader = DamageEntry ? Cast<UTndaDamageReader>(DamageEntry->Get()) : nullptr;
	if (CommandReader && DamageReader)
	{
		TArray<FString> Errors;
		CommandReader->ValidateDamageReferences(*DamageReader, Errors);
		if (!Errors.IsEmpty())
		{
			OutErrors.Add(TEXT("Command"), MoveTemp(Errors));
		}
	}
	// 3. 暫時 Reader 離開前清空，不留 Montage 等強參照等待 GC。
	for (auto& Pair : Readers)
	{
		Pair.Value->Reset();
	}
	return OutErrors.IsEmpty();
}

#endif
