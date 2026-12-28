// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaDataTableSubsystem.h"
#include "DataTable/TndaDataTableReader.h"
#include "DataTable/TndaDataTableSettings.h"
#include "DataTable/TndaCommandReader.h"
#include "DataTable/TndaDamageReader.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFlow/TndaGameFlowSubsystem.h"
#include "TndaFighter.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Misc/MessageDialog.h"
#endif

void UTndaDataTableSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// 1. 每個 GameInstance 取得一次設定快照；同次遊戲內的設定清單修改不會偷偷替換管理中的表格。
	// 初始化時只建立登記快照；選單進入時不能由此同步載入戰鬥表格及招式動畫。
	bInitialized = true;
	bEndPlayRequested = false;
	const auto Registrations = GetDefault<UTndaDataTableSettings>()->Tables;
	// 2. 保存軟路徑；首次使用才建立 Reader，正式對戰由 loading 先非同步載入資產。
	for (const auto& Pair : Registrations)
	{
		FTndaManagedTable& Entry = ManagedTables.Add(Pair.Key);
		Entry.Asset = Pair.Value;
	}
	UE_LOG(LogTndaFighter, Log, TEXT("DataTables Initialize GI=%s Tables=%d"), *GetNameSafe(GetGameInstance()), ManagedTables.Num());
}

void UTndaDataTableSubsystem::Deinitialize()
{
	// 1. 先關閉新查詢，再清理既有資料；其他物件在結束流程中查表時，不會重新建立即將釋放的快取。
	bInitialized = false;
	ReleasePreparedTables();
	ManagedTables.Reset();
	Super::Deinitialize();
}

void UTndaDataTableSubsystem::ReleasePreparedTables()
{
	// 保存登記軟路徑，讓返回選單後同一 GameInstance 的下一次準備仍能使用原設定。
	for (auto& Pair : ManagedTables)
	{
		FTndaManagedTable& Entry = Pair.Value;
		// 共用資產只有實際訂閱的登記保存有效 handle。
		if (IsValid(Entry.Table) && Entry.ChangedHandle.IsValid())
		{
			Entry.Table->OnDataTableChanged().Remove(Entry.ChangedHandle);
		}
		Entry.ChangedHandle.Reset();
		if (IsValid(Entry.Reader))
		{
			Entry.Reader->Reset();
		}
		Entry.Reader = nullptr;
		Entry.Table = nullptr;
		Entry.State = ETndaTableState::Unprepared;
	}
	UE_LOG(LogTndaFighter, Log, TEXT("DataTables Release GI=%s Tables=%d"), *GetNameSafe(GetGameInstance()), ManagedTables.Num());
}

const UTndaDataTableReader* UTndaDataTableSubsystem::FindPreparedTable(FName TableId)
{
	// 1. Failed 是持續狀態，下一次表格通知或明確釋放前不重試。
	FTndaManagedTable* Entry = ManagedTables.Find(TableId);
	if (!bInitialized || !Entry || Entry->State == ETndaTableState::Failed)
	{
		return nullptr;
	}
	if (!IsValid(Entry->Reader))
	{
		Entry->Table = Entry->Asset.LoadSynchronous();
		if (TableId.IsNone() || !IsValid(Entry->Table))
		{
			Entry->State = ETndaTableState::Failed;
			ReportErrors(TableId, Entry->Asset.ToString(), { TEXT("Row=* Field=Registration: TableId 不可為 None，且資產必須可載入為 DataTable。") });
			return nullptr;
		}
		Entry->Reader = CreateReader(TableId, this);
		// 同資產多 TableId 僅訂閱一次；先註冊者在釋放時移除委派。
		bool bAlreadySubscribed = false;
		for (const auto& Pair : ManagedTables)
		{
			bAlreadySubscribed |= Pair.Key != TableId && Pair.Value.Table == Entry->Table && Pair.Value.ChangedHandle.IsValid();
		}
		if (!bAlreadySubscribed)
		{
			Entry->ChangedHandle = Entry->Table->OnDataTableChanged().AddUObject(this, &ThisClass::InvalidateTable, Entry->Table.Get());
		}
	}
	// 2. 只有 Unprepared 會整表處理；Ready 直接命中，PreparationCount 因此只統計真正的準備嘗試。
	if (Entry->State == ETndaTableState::Unprepared)
	{
		TArray<FString> Errors;
		const bool bPrepared = Entry->Reader->Prepare(Entry->Table, Errors);
		++Entry->PreparationCount;
		// Reader 的成功回傳與空錯誤清單必須同時成立，避免專用驗證追加錯誤後仍發佈部分結果。
		Entry->State = bPrepared && Errors.IsEmpty() ? ETndaTableState::Ready : ETndaTableState::Failed;
		UE_LOG(LogTndaFighter, Log, TEXT("DataTables Prepare GI=%s TableId=%s Pass=%d Success=%d"),
			*GetNameSafe(GetGameInstance()), *TableId.ToString(), Entry->PreparationCount, Entry->State == ETndaTableState::Ready);
		if (Entry->State == ETndaTableState::Failed)
		{
			// 在顯示錯誤對話框前清掉整理到一半的資料；即使對話框處理巢狀事件，也不能查到失敗快取。
			Entry->Reader->Reset();
			ReportErrors(TableId, GetPathNameSafe(Entry->Table), Errors);
			return nullptr;
		}
#if WITH_EDITOR
		// 單表成功後才做跨表檢查；首次準備與失效後重建都會經過這裡，因此 Damage 端 Reimport 也能發現 Command 的失效參照。
		ValidateCrossTableReferences(TableId);
		if (Entry->State == ETndaTableState::Failed)
		{
			return nullptr;
		}
#endif
	}
	// 3. 對外只提供 const Reader；更新與失效仍統一經由本 Subsystem 管理。
	return Entry->Reader;
}

UTndaDataTableReader* UTndaDataTableSubsystem::CreateReader(FName TableId, UObject* Outer)
{
	// TableId 決定整理規則，資產名稱不參與分派；Command 以外的表只取得通用 Row 副本能力。
	// Subsystem 以自己為 Outer，實際 GC 保護則由 ManagedTables 的 UPROPERTY 參照負責；其他呼叫端自行保護回傳物件。
	if (TableId == TEXT("Command"))
	{
		return NewObject<UTndaCommandReader>(Outer);
	}
	if (TableId == TEXT("Damage"))
	{
		return NewObject<UTndaDamageReader>(Outer);
	}
	return NewObject<UTndaDataTableReader>(Outer);
}

#if WITH_EDITOR
void UTndaDataTableSubsystem::LogErrors(FName TableId, const FString& Source, const TArray<FString>& Errors)
{
	// 先完整寫入每筆錯誤再寫總數；呼叫端之後即使略過重複彈窗，其他表格的錯誤也不會遺失。
	for (const FString& Error : Errors)
	{
		UE_LOG(LogTndaFighter, Error, TEXT("DataTables TableId=%s Source=%s %s"), *TableId.ToString(), *Source, *Error);
	}
	UE_LOG(LogTndaFighter, Error, TEXT("DataTables TableId=%s Source=%s Errors=%d; cache unavailable."), *TableId.ToString(), *Source, Errors.Num());
}

void UTndaDataTableSubsystem::ValidateCrossTableReferences(FName PreparedTableId)
{
	// 1. 只有 Command／Damage 完成準備才需要檢查，且兩表都必須是 Ready；任一表未登記、未準備或已失敗都不重複檢查。
	// 直接讀取登記狀態，不呼叫 FindPreparedTable，避免在準備流程內巢狀觸發另一表的 Prepare 與對話框。
	if (PreparedTableId != TEXT("Command") && PreparedTableId != TEXT("Damage"))
	{
		return;
	}
	FTndaManagedTable* CommandEntry = ManagedTables.Find(TEXT("Command"));
	FTndaManagedTable* DamageEntry = ManagedTables.Find(TEXT("Damage"));
	if (!CommandEntry || !DamageEntry || CommandEntry->State != ETndaTableState::Ready || DamageEntry->State != ETndaTableState::Ready)
	{
		return;
	}
	const UTndaCommandReader* CommandReader = Cast<UTndaCommandReader>(CommandEntry->Reader);
	const UTndaDamageReader* DamageReader = Cast<UTndaDamageReader>(DamageEntry->Reader);
	if (!CommandReader || !DamageReader)
	{
		return;
	}
	// 2. 參照缺失視為 Command 表的資料錯誤：清掉 Command 快取並標記 Failed，沿用單表失敗的列錯與停止 PIE 流程。
	// Damage 表本身仍為 Ready；修正資料後須 Reimport Command 或重啟 PIE 才會重新準備並再次檢查。
	TArray<FString> Errors;
	CommandReader->ValidateDamageReferences(*DamageReader, Errors);
	if (Errors.IsEmpty())
	{
		return;
	}
	CommandEntry->State = ETndaTableState::Failed;
	CommandEntry->Reader->Reset();
	ReportErrors(TEXT("Command"), GetPathNameSafe(CommandEntry->Table), Errors);
}
#endif

void UTndaDataTableSubsystem::InvalidateTable(UDataTable* ChangedTable)
{
	// 原生通知沒有 RowName，而且同一次編輯可能重複發送；每次只做可重複執行的 Reset／標記。
	// 所有引用同一資產的 TableId 一起失效，下次各自查找時才 Prepare，避免在通知堆疊內反覆重建。
	for (auto& Pair : ManagedTables)
	{
		FTndaManagedTable& Entry = Pair.Value;
		if (Entry.Table == ChangedTable && IsValid(Entry.Reader))
		{
			Entry.Reader->Reset();
			Entry.State = ETndaTableState::Unprepared;
			UE_LOG(LogTndaFighter, Verbose, TEXT("DataTables Invalidate GI=%s TableId=%s"), *GetNameSafe(GetGameInstance()), *Pair.Key.ToString());
		}
	}
}

void UTndaDataTableSubsystem::ReportErrors(FName TableId, const FString& Source, const TArray<FString>& Errors)
{
	// 對戰準備交給跨 World 模態；不能先走舊 Editor 原生框並停止 PIE，讓使用者錯過統一確認。
	UTndaGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>() : nullptr;
	if (Flow && Flow->GetCombatPreparationState() == ETndaCombatPreparationState::LoadingMontages)
	{
		const FString Summary = FString::Printf(TEXT("資料驗證失敗：%s\n資料來源：%s\n%s"),
			*TableId.ToString(), *Source, *FString::Join(Errors, TEXT("\n")));
		UE_LOG(LogTndaFighter, Error, TEXT("%s"), *Summary);
		Flow->ShowPreparationFailure(GetWorld(), Summary);
		return;
	}
#if WITH_EDITOR
	// 1. 先完整寫入可依 TableId 搜尋的診斷，格式與 Reimport 即時驗證相同。
	LogErrors(TableId, Source, Errors);
	// 2. 只有本 Subsystem 所屬 World 正在 PIE，且 Editor 有有效 PlayWorld，才提示並請求停止。
	// 非 PIE 的 Editor 檢查保留日誌即可，不應因測試或離線驗證失敗而提出停止遊戲請求。
	const UWorld* World = GetWorld();
	if (!bEndPlayRequested && World && World->WorldType == EWorldType::PIE && GEditor && GEditor->PlayWorld)
	{
		// Modal 可能處理巢狀 Editor 事件，先設閘門，避免同次失敗重複彈窗。
		bEndPlayRequested = true;
		// 摘要最多三筆，完整清單留在 Output Log，避免大量錯誤使對話框難以閱讀或操作。
		FString Summary;
		for (int32 Index = 0; Index < FMath::Min(Errors.Num(), 3); ++Index)
		{
			Summary += FString::Printf(TEXT("%d. %s\n"), Index + 1, *Errors[Index]);
		}
		const FText Message = FText::FromString(FString::Printf(
			TEXT("表格資料驗證失敗，將停止本次 PIE。\n\n表格：%s\n資料來源：%s\n錯誤數量：%d\n\n錯誤摘要（最多三筆）：\n%s\n完整錯誤請至 Output Log 搜尋「DataTables TableId=%s」。\n修正資料並 Reimport 後，重新啟動 PIE。\n\n按「確定」後停止 PIE。"),
			*TableId.ToString(), *Source, Errors.Num(), *Summary, *TableId.ToString()));
		FMessageDialog::Open(EAppMsgCategory::Error, EAppMsgType::Ok, Message,
			FText::FromString(TEXT("資料驗證失敗 — PIE 將停止")));
		// 3. 等使用者關閉提示後再提出延後停止請求；由 Editor 後續 Tick 正常清理 PIE，
		// 不在 Subsystem 初始化或 Row 迭代尚未返回時直接銷毀 World。
		GEditor->RequestEndPlayMap();
	}
#else
	// 非 Editor 沒有詳細來源驗證與停止 PIE 流程；仍保留資料不可用警告，呼叫端以失敗結果停止操作。
	UE_LOG(LogTndaFighter, Warning, TEXT("DataTables TableId=%s Source=%s unavailable."), *TableId.ToString(), *Source);
#endif
}
