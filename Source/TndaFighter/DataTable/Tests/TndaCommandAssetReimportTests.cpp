// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DataTable/TndaCommandData.h"
#include "EditorReimportHandler.h"
#include "Engine/DataTable.h"
#include "Factories/ReimportDataTableFactory.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

/** 僅 Editor 測試使用：在既有 PIE 攻擊中走正式 Reimport，不讓 Automation runner 先停止世界。
 * 固定操作 DT_Command，讀取其已登記 CSV、廣播正式更新，不儲存 package；呼叫者須還原來源與資產。
 * 失敗只記 Error，由外部 probe 判失敗；不建立世界、角色、計時器或輸入。 */
static FAutoConsoleCommand GReimportCommandForCpuPIETest(
	TEXT("tnda.Test.ReimportCommand"),
	TEXT("Editor test only: reimport DT_Command from its registered CSV without saving."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/DataTable/DT_Command.DT_Command"));
		if (!Table || !FReimportManager::Instance()->Reimport(
			Table, false, false, FString(), nullptr, INDEX_NONE, false, true, false))
		{
			UE_LOG(LogTemp, Error, TEXT("CPU_REIMPORT result=FAIL asset=/Game/DataTable/DT_Command"));
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("CPU_REIMPORT result=PASS asset=/Game/DataTable/DT_Command"));
	}));

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaCommandAssetReimportTest,
	"TndaFighter.DataTable.CommandAssetReimport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTndaCommandAssetReimportTest::RunTest(const FString& Parameters)
{
	UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/DataTable/DT_Command.DT_Command"));
	if (!TestNotNull(TEXT("正式 DT_Command 可載入"), Table)) { return false; }
	UPackage* Package = Table->GetOutermost();
	const bool bWasDirty = Package->IsDirty();

	TArray<FString> SourceFiles;
	TestTrue(TEXT("正式 DT_Command 有可用的 Reimport handler"), FReimportManager::Instance()->CanReimport(Table, &SourceFiles));
	UReimportDataTableFactory* ReimportFactory = NewObject<UReimportDataTableFactory>();
	ReimportFactory->AutomatedImportSettings.ImportRowStruct = FTndaCommandRow::StaticStruct();
	ReimportFactory->AutomatedImportSettings.ImportType = ECSVImportType::ECSV_DataTable;
	TestTrue(TEXT("正式 DT_Command 可由 AssetImportData Reimport"), FReimportManager::Instance()->Reimport(
		Table, false, false, FString(), ReimportFactory, INDEX_NONE, false, true, false));
	TestTrue(TEXT("Reimport 後 RowStruct 保持 TndaCommandRow"), Table->GetRowStruct() == FTndaCommandRow::StaticStruct());
	const FTndaCommandRow* Row = Table->FindRow<FTndaCommandRow>(TEXT("3"), TEXT("CameraShot reimport test"));
	if (TestNotNull(TEXT("Reimport 後保留正式第 3 列"), Row))
	{
		TestEqual(TEXT("Reimport 後讀回 UpperBodyCloseUp"), Row->CameraShot, ECombatCameraShot::UpperBodyCloseUp);
	}

	// Automation 不應改變使用者原本的儲存狀態；正式資產內容另由提交中的 uasset 保存。
	Package->SetDirtyFlag(bWasDirty);
	return true;
}

#endif
