// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaDamageData.h"
#include "DataTable/TndaDataTableEditorValidation.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaReimportValidationTest,
	"TndaFighter.DataTable.ReimportValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** Reimport 即時驗證與 Subsystem 共用 Reader 與跨表規則：合法登記通過、跨表缺失歸入 Command、單表來源錯誤只列該表。 */
bool FTndaReimportValidationTest::RunTest(const FString& Parameters)
{
	const FString DamageCsv = TEXT("ID,Title,Damage,Hitstun,Blockstun,HitPushX\n1,輕擊,10,12,8,-30\n2,零傷害,0,0,0,0\n");
	const FString CommandCsv = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("1,基本攻擊,X,AM_Attack_01,1,0,None,1,hand_r,\"head,pelvis\",,,\n")
		TEXT("3,第二攻擊,Y,AM_Attack_02,1,0,None,2,hand_l,calf_l,,,\n");
	const FString DamagePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week07ReimportValidationDamage.csv"));
	const FString CommandPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week07ReimportValidationCommand.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(DamagePath), true);
	if (!TestTrue(TEXT("建立隔離的 Damage 來源"), FFileHelper::SaveStringToFile(DamageCsv, *DamagePath))
		|| !TestTrue(TEXT("建立隔離的 Command 來源"), FFileHelper::SaveStringToFile(CommandCsv, *CommandPath)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*DamagePath);
		IFileManager::Get().Delete(*CommandPath);
	};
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
	const TMap<FName, TSoftObjectPtr<UDataTable>> Tables = { { TEXT("Command"), CommandTable.Get() }, { TEXT("Damage"), DamageTable.Get() } };
	const auto HasField = [](const TArray<FString>* Errors, const FString& Field)
	{
		return Errors && Errors->ContainsByPredicate([&Field](const FString& Error) { return Error.Contains(TEXT("Field=") + Field + TEXT(":")); });
	};

	TMap<FName, TArray<FString>> Errors;
	TestTrue(TEXT("合法登記全部通過"), TndaDataTableEditorValidation::ValidateTables(Tables, Errors));
	TestTrue(TEXT("通過時沒有任何錯誤"), Errors.IsEmpty());

	// Command 指向不存在的 Damage ID：跨表缺失歸入 Command，Damage 表本身沒有錯誤。
	const FTndaCommandRow Original = *CommandTable->FindRow<FTndaCommandRow>(TEXT("3"), TEXT("Command fixture"));
	FTndaCommandRow Broken = Original;
	Broken.Damage = 99;
	CommandTable->AddRow(TEXT("3"), Broken);
	TestFalse(TEXT("跨表缺失使驗證失敗"), TndaDataTableEditorValidation::ValidateTables(Tables, Errors));
	TestTrue(TEXT("跨表錯誤歸入 Command 的 Damage 欄"), HasField(Errors.Find(TEXT("Command")), TEXT("Damage")));
	TestFalse(TEXT("Damage 表沒有錯誤"), Errors.Contains(TEXT("Damage")));
	CommandTable->AddRow(TEXT("3"), Original);

	// Damage 來源非法：只有 Damage 列錯；Command 單表仍通過，且因 Damage 未準備而不做跨表檢查。
	TestTrue(TEXT("寫入非法的 Damage 來源"), FFileHelper::SaveStringToFile(TEXT("ID,Title,Damage,Hitstun,Blockstun,HitPushX\n1,負值,-1,0,0,0\n2,零傷害,0,0,0,0\n"), *DamagePath));
	TestFalse(TEXT("來源錯誤使驗證失敗"), TndaDataTableEditorValidation::ValidateTables(Tables, Errors));
	TestTrue(TEXT("來源錯誤定位 Damage 表的 Damage 欄"), HasField(Errors.Find(TEXT("Damage")), TEXT("Damage")));
	TestFalse(TEXT("Command 不因 Damage 來源錯誤而列錯"), Errors.Contains(TEXT("Command")));
	return true;
}

#endif
