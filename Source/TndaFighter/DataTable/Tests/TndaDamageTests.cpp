// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DataTable/TndaCommandReader.h"
#include "DataTable/TndaDamageReader.h"
#include "DataTable/TndaDataTableSettings.h"
#include "DataTable/TndaDataTableSubsystem.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaDamageValidationTest,
	"TndaFighter.DataTable.DamageValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 用隔離來源驗證 Damage 表的六欄契約（ID,Title,Damage,Hitstun,Blockstun,HitPushX）與完整錯誤矩陣，絕不覆寫正式 CSV。 */
bool FTndaDamageValidationTest::RunTest(const FString& Parameters)
{
	const FString Header = TEXT("ID,Title,Damage,Hitstun,Blockstun,HitPushX\n");
	const FString ValidRows = TEXT("1,輕擊,10,12,8,-30\n2,零傷害,0,0,0,0\n");
	const FString SourcePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week07DamageValidation.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SourcePath), true);
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*SourcePath); };
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());
	Table->RowStruct = FTndaDamageRow::StaticStruct();
	Table->ImportKeyField = TEXT("ID");
	Table->AssetImportData->Update(SourcePath);
	TestEqual(TEXT("原生 CSV 匯入沒有錯誤"), Table->CreateTableFromCSVString(Header + ValidRows).Num(), 0);
	TStrongObjectPtr<UTndaDamageReader> Reader(NewObject<UTndaDamageReader>());
	const auto HasField = [](const TArray<FString>& Errors, const FString& Field)
	{
		return Errors.ContainsByPredicate([&Field](const FString& Error) { return Error.Contains(TEXT("Field=") + Field + TEXT(":")); });
	};
	TestTrue(TEXT("寫入合法來源"), FFileHelper::SaveStringToFile(Header + ValidRows, *SourcePath));
	TArray<FString> Errors;
	TestTrue(TEXT("合法六欄可準備整表"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("合法來源沒有錯誤"), Errors.IsEmpty());
	TestTrue(TEXT("數值 ID 1 已整理"), Reader->ContainsDamageId(1));
	TestTrue(TEXT("Damage=0 是合法值"), Reader->ContainsDamageId(2));
	TestFalse(TEXT("不存在的 ID 不會被整理"), Reader->ContainsDamageId(3));
	const auto CheckSource = [&](const FString& Csv, const FString& Field)
	{
		TestTrue(TEXT("寫入隔離的 CSV 案例"), FFileHelper::SaveStringToFile(Csv, *SourcePath));
		TArray<FString> SourceErrors;
		TestFalse(TEXT("來源錯誤使整表準備失敗"), Reader->Prepare(Table.Get(), SourceErrors));
		TestTrue(*FString::Printf(TEXT("來源錯誤定位欄位 %s"), *Field), HasField(SourceErrors, Field));
	};
	// 舊三欄 CSV 不再合法：硬直欄位不能靜默補 0。
	CheckSource(TEXT("ID,Title,Damage\n1,測試,10\n"), TEXT("Header"));
	CheckSource(TEXT("ID,Title\n1,測試\n"), TEXT("Header"));
	// 舊五欄（沒有 HitPushX）也不再合法：推拉距離不能靜默補 0。
	CheckSource(TEXT("ID,Title,Damage,Hitstun,Blockstun\n1,測試,10,0,0\n"), TEXT("Header"));
	CheckSource(TEXT("ID,Title,Damage,Hitstun,Blockstun,HitPushX,Extra\n1,測試,1,0,0,0,0\n"), TEXT("Header"));
	CheckSource(TEXT("id,Title,Damage,Hitstun,Blockstun,HitPushX\n") + ValidRows, TEXT("ID"));
	CheckSource(TEXT("ID,Damage,Title,Hitstun,Blockstun,HitPushX\n1,10,測試,0,0,0\n"), TEXT("Damage"));
	CheckSource(TEXT("ID,Title,Damage,Blockstun,Hitstun,HitPushX\n1,測試,10,0,0,0\n"), TEXT("Hitstun"));
	CheckSource(TEXT("ID,Title,Damage,Hitstun,Blockstun,Push\n1,測試,10,0,0,0\n"), TEXT("HitPushX"));
	CheckSource(Header + TEXT("1,少欄,10\n"), TEXT("CSV"));
	CheckSource(Header + TEXT("1,\"未閉合,10,0,0,0\n"), TEXT("CSV"));
	CheckSource(Header + TEXT("1,重複,10,0,0,0\n1,重複,20,0,0,0\n"), TEXT("ID"));
	for (const TCHAR* Id : { TEXT("01"), TEXT("+1"), TEXT("1abc"), TEXT("2147483648") })
	{
		CheckSource(Header + FString::Printf(TEXT("%s,測試,10,0,0,0\n"), Id), TEXT("ID"));
	}
	for (const TCHAR* Damage : { TEXT("-1"), TEXT("1abc"), TEXT("2147483648"), TEXT("1.5"), TEXT("") })
	{
		CheckSource(Header + FString::Printf(TEXT("1,測試,%s,0,0,0\n"), Damage), TEXT("Damage"));
		// 硬直兩欄與 Damage 同一套整數契約：負值、非整數、溢位與空白都擋下。
		CheckSource(Header + FString::Printf(TEXT("1,測試,10,%s,0,0\n"), Damage), TEXT("Hitstun"));
		CheckSource(Header + FString::Printf(TEXT("1,測試,10,0,%s,0\n"), Damage), TEXT("Blockstun"));
	}
	// HitPushX：可帶正負號與小數；科學記號、非數字、空白、只有符號、雙符號與尾隨文字都擋下（hit-push-shake）。
	for (const TCHAR* Push : { TEXT("1e3"), TEXT("abc"), TEXT(""), TEXT("-"), TEXT("--5"), TEXT("5cm"), TEXT("1.2.3"), TEXT("nan"), TEXT("inf") })
	{
		CheckSource(Header + FString::Printf(TEXT("1,測試,10,0,0,%s\n"), Push), TEXT("HitPushX"));
	}
	for (const TCHAR* Push : { TEXT("-30"), TEXT("20"), TEXT("0"), TEXT("+12.5"), TEXT("-0.5") })
	{
		TestTrue(TEXT("寫入合法 HitPushX 案例"), FFileHelper::SaveStringToFile(Header + FString::Printf(TEXT("1,測試,10,0,0,%s\n"), Push), *SourcePath));
		TArray<FString> PushErrors;
		Reader->Prepare(Table.Get(), PushErrors);
		TestFalse(*FString::Printf(TEXT("合法 HitPushX %s 不報錯"), Push), HasField(PushErrors, TEXT("HitPushX")));
	}
	IFileManager::Get().Delete(*SourcePath);
	Errors.Reset();
	TestFalse(TEXT("遺失來源無法準備"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("遺失來源定位 Source"), HasField(Errors, TEXT("Source")));
	FFileHelper::SaveStringToFile(Header + ValidRows, *SourcePath);
	Table->ImportKeyField.Empty();
	Errors.Reset();
	TestFalse(TEXT("未指定 ID key 拒絕準備"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("ImportKeyField 定位"), HasField(Errors, TEXT("ImportKeyField")));
	Table->ImportKeyField = TEXT("ID");
	// Row 層級：來源仍合法，但 DataTable Editor 的暫時修改造成空 Title 或負扣血量。
	FTndaDamageRow Row = *Table->FindRow<FTndaDamageRow>(TEXT("1"), TEXT("Damage fixture"));
	Row.Title = TEXT("   ");
	Row.Damage = -5;
	Row.Hitstun = -1;
	Row.Blockstun = -2;
	Table->AddRow(TEXT("1"), Row);
	Errors.Reset();
	TestFalse(TEXT("Row 層級錯誤不發佈快取"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("Title、Damage、Hitstun 與 Blockstun 都完整列出"),
		HasField(Errors, TEXT("Title")) && HasField(Errors, TEXT("Damage")) && HasField(Errors, TEXT("Hitstun")) && HasField(Errors, TEXT("Blockstun")));
	// Reader 失敗時由 Subsystem 負責 Reset 並拒絕發佈；與 Command Reader 相同，這裡不要求 Reader 自行清空部分結果。
	Table->EmptyTable();
	Errors.Reset();
	TestFalse(TEXT("空表拒絕準備"), Reader->Prepare(Table.Get(), Errors));
	Table->RowStruct = FTableRowBase::StaticStruct();
	Table->AddRow(TEXT("1"), FTableRowBase());
	Errors.Reset();
	TestFalse(TEXT("錯誤 RowStruct 拒絕準備"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("RowStruct 定位"), HasField(Errors, TEXT("RowStruct")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaDamageLookupTest,
	"TndaFighter.DataTable.DamageLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 經正式 GI 入口驗證命中當下查表、失效後重建，以及 Command→Damage 跨表檢查的首次準備與 Reimport 兩條路徑。 */
bool FTndaDamageLookupTest::RunTest(const FString& Parameters)
{
	const FString DamageCsv = TEXT("ID,Title,Damage,Hitstun,Blockstun,HitPushX\n1,輕擊,10,12,8,-30\n2,零傷害,0,18,0,12.5\n");
	const FString CommandCsv = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("1,基本攻擊,X,AM_Attack_01,1,0,None,1,hand_r,\"head,pelvis\",,,\n")
		TEXT("3,第二攻擊,Y,AM_Attack_02,1,0,None,2,hand_l,calf_l,,,\n");
	const FString DamagePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week07DamageLookup.csv"));
	const FString CommandPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week07DamageLookupCommand.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(DamagePath), true);
	if (!TestTrue(TEXT("建立隔離的 Damage 來源"), FFileHelper::SaveStringToFile(DamageCsv, *DamagePath))
		|| !TestTrue(TEXT("建立隔離的 Command 來源"), FFileHelper::SaveStringToFile(CommandCsv, *CommandPath)))
	{
		return false;
	}
	UTndaDataTableSettings* Settings = GetMutableDefault<UTndaDataTableSettings>();
	const auto SavedRegistrations = Settings->Tables;
	TStrongObjectPtr<UDataTable> DamageTable(NewObject<UDataTable>());
	DamageTable->RowStruct = FTndaDamageRow::StaticStruct();
	DamageTable->ImportKeyField = TEXT("ID");
	DamageTable->AssetImportData->Update(DamagePath);
	TestEqual(TEXT("Damage 原生匯入沒有錯誤"), DamageTable->CreateTableFromCSVString(DamageCsv).Num(), 0);
	TStrongObjectPtr<UDataTable> CommandTable(NewObject<UDataTable>());
	CommandTable->RowStruct = FTndaCommandRow::StaticStruct();
	CommandTable->ImportKeyField = TEXT("ID");
	CommandTable->AssetImportData->Update(CommandPath);
	TestEqual(TEXT("Command 原生匯入沒有錯誤"), CommandTable->CreateTableFromCSVString(CommandCsv).Num(), 0);
	// 登記順序不再觸發預載；需要跨表檢查的使用端先準備 Damage，再準備 Command。
	Settings->Tables = { { TEXT("Command"), CommandTable.Get() }, { TEXT("Damage"), DamageTable.Get() } };
	// 相同 pattern 的 AddExpectedError 只登記一次，因此在此一次宣告整個測試的預期數量：
	// ReportErrors 每次記錄「每筆錯誤＋一筆總數」，下方 Reimport 路徑與首次準備路徑各失效一招，共 4 筆 Error。
	// pattern 帶 Source= 以排除同前綴的「Montage 沒有 Damage Notify State」Warning，本週第 03 批前每次 Prepare 都會記錄它。
	AddExpectedError(TEXT("DataTables TableId=Command Source="), EAutomationExpectedErrorFlags::Contains, 4);
	ON_SCOPE_EXIT
	{
		Settings->Tables = SavedRegistrations;
		IFileManager::Get().Delete(*DamagePath);
		IFileManager::Get().Delete(*CommandPath);
	};
	{
		TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
		GameInstance->Init();
		FTndaDamage Damage;
		TestTrue(TEXT("命中當下可查到 ID 1"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 1, Damage));
		TestEqual(TEXT("ID 1 的扣血量"), Damage.Damage, 10);
		TestEqual(TEXT("ID 1 的 Title"), Damage.Title, FString(TEXT("輕擊")));
		TestEqual(TEXT("ID 1 的數值 ID"), Damage.Id, 1);
		TestEqual(TEXT("ID 1 的受擊硬直設計幀"), Damage.Hitstun, 12);
		TestEqual(TEXT("ID 1 的防禦硬直設計幀"), Damage.Blockstun, 8);
		TestEqual(TEXT("ID 1 的推拉距離"), Damage.HitPushX, -30.0f);
		TestTrue(TEXT("Damage=0 仍是合法查表結果"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 2, Damage));
		TestEqual(TEXT("ID 2 的扣血量為 0"), Damage.Damage, 0);
		TestEqual(TEXT("Damage 為 0 的列仍可提供硬直"), Damage.Hitstun, 18);
		TestEqual(TEXT("小數推拉距離"), Damage.HitPushX, 12.5f);
		TestFalse(TEXT("不存在的 ID 查表失敗"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 3, Damage));
		TestTrue(TEXT("查表失敗清空輸出"), Damage.Id == 0 && Damage.Damage == 0 && Damage.Title.IsEmpty());
		TestFalse(TEXT("無效 GameInstance 查表失敗"), UTndaDamageReader::TryGetDamage(nullptr, 1, Damage));
		FTndaCommand Command;
		TestTrue(TEXT("跨表通過後 Command 可選招"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Command));
		TestEqual(TEXT("Command 副本只快照 Damage ID"), Command.DamageId, 1);
		TestEqual(TEXT("Command 副本保存 Hitbox"), Command.Hitbox, FName(TEXT("hand_r")));
		TestTrue(TEXT("Command 副本保存 Hurtboxes"), Command.Hurtboxes == TArray<FName>{ FName(TEXT("head")), FName(TEXT("pelvis")) });
		// Damage 表修改後通知失效；下一次查表取得新值，Command 快取不受影響。
		FTndaDamageRow Updated = *DamageTable->FindRow<FTndaDamageRow>(TEXT("1"), TEXT("Damage fixture"));
		Updated.Damage = 25;
		Updated.Hitstun = 30;
		DamageTable->AddRow(TEXT("1"), Updated);
		DamageTable->OnDataTableChanged().Broadcast();
		DamageTable->OnDataTableChanged().Broadcast();
		TestTrue(TEXT("通知後下一次查表重建"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 1, Damage));
		TestEqual(TEXT("下一次查表取得新扣血量"), Damage.Damage, 25);
		TestEqual(TEXT("下一次查表取得新硬直，不在出招時快照"), Damage.Hitstun, 30);
		TestTrue(TEXT("Damage 重建且參照仍存在時 Command 保持可用"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("Y"), {}, Command));
		// PIE 中 Reimport 路徑：Damage 表刪掉 Command 引用的 ID，下一次查 Damage 表時觸發跨表檢查並讓 Command 失敗。
		DamageTable->RemoveRow(TEXT("1"));
		DamageTable->OnDataTableChanged().Broadcast();
		TestTrue(TEXT("Damage 表本身仍可查詢其他 ID"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 2, Damage));
		TestFalse(TEXT("已被刪除的 ID 查表失敗"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 1, Damage));
		TestFalse(TEXT("跨表失敗後 Command 不提供快取"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("Y"), {}, Command));
		TestFalse(TEXT("失敗狀態不重複檢查也不回退"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Command));
		// 只修正 Damage 表不會清除 Command 的失敗狀態；與 Week 06 相同，需 Reimport Command 或重啟 PIE。
		DamageTable->AddRow(TEXT("1"), Updated);
		DamageTable->OnDataTableChanged().Broadcast();
		TestTrue(TEXT("補回 ID 後 Damage 表重建"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 1, Damage));
		TestFalse(TEXT("Damage 側修正不清除 Command 的 Failed"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Command));
		// Command 端通知後重新準備，兩表皆 Ready 再次檢查並通過。
		CommandTable->OnDataTableChanged().Broadcast();
		TestTrue(TEXT("Command 通知後重建並通過跨表檢查"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Command));
		GameInstance->Shutdown();
	}
	// 首次準備路徑：Command 指向不存在的 Damage ID，先備妥 Damage 後讀 Command 才列錯；Damage 表照常可用。
	{
		FTndaCommandRow Broken = *CommandTable->FindRow<FTndaCommandRow>(TEXT("3"), TEXT("Command fixture"));
		Broken.Damage = 99;
		CommandTable->AddRow(TEXT("3"), Broken);
		TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
		GameInstance->Init();
		FTndaCommand Command;
		FTndaDamage Damage;
		TestTrue(TEXT("首次準備 Damage 表可用"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 1, Damage));
		TestFalse(TEXT("首次準備跨表失敗後 Command 不可用"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Command));
		TestTrue(TEXT("跨表失敗時 Damage 表仍可用"), UTndaDamageReader::TryGetDamage(GameInstance.Get(), 1, Damage));
		GameInstance->Shutdown();
	}
	return true;
}

#endif
