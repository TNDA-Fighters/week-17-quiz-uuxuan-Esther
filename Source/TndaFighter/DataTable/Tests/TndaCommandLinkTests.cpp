// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaCommandReader.h"
#include "DataTable/TndaDataTableSettings.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaCommandLinkTest,
	"TndaFighter.DataTable.CommandLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 以隔離的十二欄 CSV 經正式 Reader 檢查合法清單與整表連接；保留既有 CameraShot，不修改正式來源或資產。 */
bool FTndaCommandLinkTest::RunTest(const FString& Parameters)
{
	const FString Csv = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("1,起手,X,AM_Attack_01,1,0,None,1,hand_r,head,\" 3 , 2 \",,\n")
		TEXT("2,方向,\"6,Y\",AM_Attack_03,1,0,None,1,foot_r,head,,,\n")
		TEXT("3,後續,Y,AM_Attack_02,1,0,None,1,hand_l,head,,,\n")
		TEXT("4,集合外優先,Y,AM_Attack_03,1,100,None,1,foot_r,head,,,\n");
	const FString SourcePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week08Link.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SourcePath), true);
	if (!TestTrue(TEXT("建立隔離來源"), FFileHelper::SaveStringToFile(Csv, *SourcePath))) { return false; }
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*SourcePath); };
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());
	Table->RowStruct = FTndaCommandRow::StaticStruct();
	Table->ImportKeyField = TEXT("ID");
	Table->AssetImportData->Update(SourcePath);
	if (!TestEqual(TEXT("十二欄原生匯入成功"), Table->CreateTableFromCSVString(Csv).Num(), 0)) { return false; }
	TStrongObjectPtr<UTndaCommandReader> Reader(NewObject<UTndaCommandReader>());
	TArray<FString> Errors;
	TestTrue(TEXT("空 Link、分支與 token 外側空白合法"), Reader->Prepare(Table.Get(), Errors));
	const FTndaCommandRow Original = *Table->FindRow<FTndaCommandRow>(TEXT("1"), TEXT("Link fixture"));
	TestEqual(TEXT("原始清單不因匯入而改寫"), Original.Link, FString(TEXT(" 3 , 2 ")));
	{
		UTndaDataTableSettings* Settings = GetMutableDefault<UTndaDataTableSettings>();
		const auto Registrations = Settings->Tables;
		Settings->Tables = { { TEXT("Command"), Table.Get() } };
		TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
		GameInstance->Init();
		ON_SCOPE_EXIT { GameInstance->Shutdown(); Settings->Tables = Registrations; };
		FTndaCommand Current;
		FTndaCommand Selected;
		TestTrue(TEXT("一般起手可取得 Link 快照"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Current));
		TestTrue(TEXT("副本保存裁切後 ID 清單"), Current.Link == TArray<int32>({3, 2}));
		TestTrue(TEXT("普通起手維持全表排序"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("Y"), {}, Selected));
		TestEqual(TEXT("普通起手選集合外的高優先度"), Selected.Id, 4);
		TestTrue(TEXT("集合外高優先度不攔截合法後續"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("Y"), {}, Current.Link, Selected));
		TestEqual(TEXT("Link 集合內選中 Y"), Selected.Id, 3);
		TestTrue(TEXT("Link 集合內仍比較方向優先"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("Y"), {6}, Current.Link, Selected));
		TestEqual(TEXT("方向組合選中 ID 2"), Selected.Id, 2);
		TestFalse(TEXT("空 Link 不能退回全表"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("Y"), {}, {}, Selected));
		TestNull(TEXT("失敗清空輸出"), Selected.Montage.Get());
		TArray<FTndaCommand> Candidates;
		TestTrue(TEXT("多筆 Link 候選查詢成功"), UTndaCommandReader::GetCommandCandidates(GameInstance.Get(), Candidates, &Current.Link));
		TArray<int32> CandidateIds;
		for (const FTndaCommand& Candidate : Candidates) { CandidateIds.Add(Candidate.Id); }
		CandidateIds.Sort();
		TestTrue(TEXT("集合外高 Priority 不攔截；兩個合法 ID 各一次"), CandidateIds == TArray<int32>({2, 3}));
		const TArray<int32> EmptyLink;
		TestTrue(TEXT("空 Link 是成功但空的候選結果"), UTndaCommandReader::GetCommandCandidates(GameInstance.Get(), Candidates, &EmptyLink));
		TestTrue(TEXT("空 Link 不回退一般起手"), Candidates.IsEmpty());
		FTndaCommandRow Changed = Original;
		Changed.Link.Empty();
		Table->AddRow(TEXT("1"), Changed);
		const FTndaCommandRow NextOriginal = *Table->FindRow<FTndaCommandRow>(TEXT("3"), TEXT("Link fixture"));
		Changed = NextOriginal;
		Changed.PlayRate = 2.0f;
		Table->AddRow(TEXT("3"), Changed);
		TestTrue(TEXT("快取失效後本招 Link 副本仍可選最新下一招"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("Y"), {}, Current.Link, Selected));
		TestEqual(TEXT("下一招取得新倍率"), Selected.PlayRate, 2.0f);
		TestTrue(TEXT("本招 Link 不被更新改寫"), Current.Link == TArray<int32>({3, 2}));
		Table->RemoveRow(TEXT("3"));
		TestFalse(TEXT("下一招消失即拒絕，不用集合外備援"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("Y"), {}, Current.Link, Selected));
		Table->AddRow(TEXT("3"), NextOriginal);
		Table->AddRow(TEXT("1"), Original);
	}
	const auto CheckLink = [&](const FString& Link)
	{
		FTndaCommandRow Row = Original;
		Row.Link = Link;
		Table->AddRow(TEXT("1"), Row);
		Errors.Reset();
		TestFalse(*FString::Printf(TEXT("拒絕非法 Link '%s'"), *Link), Reader->Prepare(Table.Get(), Errors));
		TestTrue(TEXT("錯誤定位 Link 欄"), Errors.ContainsByPredicate([](const FString& Error) { return Error.Contains(TEXT("Field=Link:")); }));
	};
	for (const TCHAR* Link : { TEXT(",3"), TEXT("3,"), TEXT("3,,2"), TEXT("3,3"), TEXT("03"), TEXT("+3"), TEXT("3abc"), TEXT("2147483648"), TEXT("99"), TEXT("1") })
	{
		CheckLink(Link);
	}
	Table->AddRow(TEXT("1"), Original);
	FTndaCommandRow Next = *Table->FindRow<FTndaCommandRow>(TEXT("3"), TEXT("Link fixture"));
	Next.Link = TEXT("1");
	Table->AddRow(TEXT("3"), Next);
	Errors.Reset();
	TestFalse(TEXT("1→3→1 循環拒絕"), Reader->Prepare(Table.Get(), Errors));
	Next.Link.Empty();
	Next.Montage = Original.Montage;
	Table->AddRow(TEXT("3"), Next);
	Errors.Reset();
	TestFalse(TEXT("相鄰同 Montage 拒絕"), Reader->Prepare(Table.Get(), Errors));
	FTndaCommandRow NoLink = Original;
	NoLink.Link.Empty();
	Table->AddRow(TEXT("1"), NoLink);
	Errors.Reset();
	TestTrue(TEXT("不直接互接的不同 ID 可共用 Montage"), Reader->Prepare(Table.Get(), Errors));
	return true;
}

#endif
