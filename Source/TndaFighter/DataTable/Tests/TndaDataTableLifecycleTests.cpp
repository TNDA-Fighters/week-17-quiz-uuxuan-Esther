// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "DataTable/TndaDataTableSubsystem.h"
#include "DataTable/TndaDataTableSettings.h"
#include "DataTable/TndaDataTableReader.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaDataTableLifecycleTest,
	"TndaFighter.DataTable.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 透過正式設定、GameInstance 與公開讀表入口驗證通知、資料副本及生命週期。 */
bool FTndaDataTableLifecycleTest::RunTest(const FString& Parameters)
{
	UTndaDataTableSettings* Settings = GetMutableDefault<UTndaDataTableSettings>();
	const auto SavedRegistrations = Settings->Tables;
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());
	Table->RowStruct = FTableRowBase::StaticStruct();
	Table->AddRow(TEXT("Before"), FTableRowBase());
	Settings->Tables = { { TEXT("Lifecycle"), Table.Get() }, { TEXT("LifecycleAlias"), Table.Get() } };
	TStrongObjectPtr<UGameInstance> First(NewObject<UGameInstance>());
	TStrongObjectPtr<UGameInstance> Second(NewObject<UGameInstance>());
	First->Init();
	Second->Init();
	UTndaDataTableSubsystem* A = First->GetSubsystem<UTndaDataTableSubsystem>();
	UTndaDataTableSubsystem* B = Second->GetSubsystem<UTndaDataTableSubsystem>();
	TestNotNull(TEXT("原生 GI 自動建立管理者"), A);
	TestNotNull(TEXT("第二個 GI 自動建立管理者"), B);
	if (A && B)
	{
		const UTndaDataTableReader* ReaderA = A->FindPreparedTable(TEXT("Lifecycle"));
		const UTndaDataTableReader* ReaderB = B->FindPreparedTable(TEXT("Lifecycle"));
		TestNotNull(TEXT("首次查找準備完成"), ReaderA);
		TestNotNull(TEXT("第二個 GI 有可用資料"), ReaderB);
		TestTrue(TEXT("不同 GI 不共用可變快取"), ReaderA != ReaderB);
		FInstancedStruct Before;
		if (ReaderA && ReaderB)
		{
			TestTrue(TEXT("呼叫者取得原始 Row 副本"), ReaderA->TryGetRowCopy(TEXT("Before"), Before));
			TestTrue(TEXT("命中沿用已準備 Reader"), ReaderA == A->FindPreparedTable(TEXT("Lifecycle")));
			Table->AddRow(TEXT("After"), FTableRowBase());
			Table->RemoveRow(TEXT("Before"));
			Table->OnDataTableChanged().Broadcast();
			Table->OnDataTableChanged().Broadcast();
			TestTrue(TEXT("原表釋放 Row 後呼叫者副本仍有效"), Before.IsValid());
			ReaderA = A->FindPreparedTable(TEXT("Lifecycle"));
			FInstancedStruct After;
			TestTrue(TEXT("下一次讀取整表重建新增 Row"), ReaderA && ReaderA->TryGetRowCopy(TEXT("After"), After));
			TestFalse(TEXT("已刪除 Row 不殘留"), ReaderA && ReaderA->TryGetRowCopy(TEXT("Before"), After));
			TestFalse(TEXT("另一 GI 仍未讀取，不由第一個 GI 代建快取"), ReaderB->TryGetRowCopy(TEXT("After"), After));
			ReaderB = B->FindPreparedTable(TEXT("Lifecycle"));
			TestTrue(TEXT("另一 GI 自行重建"), ReaderB && ReaderB->TryGetRowCopy(TEXT("After"), After));
			const UTndaDataTableReader* Alias = A->FindPreparedTable(TEXT("LifecycleAlias"));
			TestTrue(TEXT("相同資產的另一 TableId 也一起失效並重建"), Alias && Alias->TryGetRowCopy(TEXT("After"), After));
			Settings->Tables.Reset();
			TestNotNull(TEXT("當前 GI 保留初始化登記快照"), A->FindPreparedTable(TEXT("Lifecycle")));
		}
		First->Shutdown();
		TestNull(TEXT("結束後不重新讀表"), A->FindPreparedTable(TEXT("Lifecycle")));
		Table->OnDataTableChanged().Broadcast();
		TestNull(TEXT("舊通知不能重新啟用已清理的管理者"), A->FindPreparedTable(TEXT("Lifecycle")));
		TestEqual(TEXT("Shutdown 已解除第一個 GI 的所有委派"), Table->OnDataTableChanged().RemoveAll(A), 0);
		TestEqual(TEXT("同 GI 多個 TableId 引用同表仍只有一個委派"), Table->OnDataTableChanged().RemoveAll(B), 1);
	}
	else
	{
		First->Shutdown();
	}
	Second->Shutdown();
	// 非 PIE 的 GI 只列錯，不能關閉 Editor 或讓錯誤資料變成可用快取。
	Settings->Tables = { { TEXT("Invalid"), TSoftObjectPtr<UDataTable>() } };
	AddExpectedError(TEXT("DataTables TableId=Invalid"), EAutomationExpectedErrorFlags::Contains, 2);
	TStrongObjectPtr<UGameInstance> Invalid(NewObject<UGameInstance>());
	Invalid->Init();
	UTndaDataTableSubsystem* InvalidSubsystem = Invalid->GetSubsystem<UTndaDataTableSubsystem>();
	TestNotNull(TEXT("錯誤登記仍完成管理者初始化"), InvalidSubsystem);
	if (InvalidSubsystem)
	{
		TestNull(TEXT("錯誤表不發佈快取"), InvalidSubsystem->FindPreparedTable(TEXT("Invalid")));
		TestNull(TEXT("同一錯誤查找不重複列錯"), InvalidSubsystem->FindPreparedTable(TEXT("Invalid")));
	}
	Invalid->Shutdown();
	Settings->Tables = SavedRegistrations;
	return true;
}

#endif
