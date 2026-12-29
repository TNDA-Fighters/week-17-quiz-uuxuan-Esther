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
	FTndaCommandOpenerTest,
	"TndaFighter.DataTable.CommandOpener",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 以 Week 11 三段連段資料驗證起手資格：待機只選可起手招式，接招只看 Link，不因重用 Montage 而循環。 */
bool FTndaCommandOpenerTest::RunTest(const FString& Parameters)
{
	bool bOpener = false;
	TestTrue(TEXT("空白 Opener 合法"), TndaCommandData::ParseOpener(TEXT(""), bOpener));
	TestTrue(TEXT("空白視為可起手"), bOpener);
	TestTrue(TEXT("只有空白字元同空白"), TndaCommandData::ParseOpener(TEXT("  "), bOpener) && bOpener);
	TestTrue(TEXT("TRUE 合法"), TndaCommandData::ParseOpener(TEXT("TRUE"), bOpener) && bOpener);
	TestTrue(TEXT("FALSE 合法"), TndaCommandData::ParseOpener(TEXT(" FALSE "), bOpener) && !bOpener);
	for (const TCHAR* Invalid : { TEXT("true"), TEXT("False"), TEXT("1"), TEXT("0"), TEXT("YES"), TEXT("TRUE,") })
	{
		TestFalse(*FString::Printf(TEXT("拒絕非法 Opener '%s'"), Invalid), TndaCommandData::ParseOpener(Invalid, bOpener));
	}
	// 收招轉向欄：預設關閉，只有明確 TRUE 才開；規則與 Opener 同樣嚴格區分大小寫。
	bool bFace = true;
	TestTrue(TEXT("空白 FaceOpponentOnEnd 合法"), TndaCommandData::ParseFaceOpponentOnEnd(TEXT(""), bFace) && !bFace);
	TestTrue(TEXT("FALSE 合法且關閉"), TndaCommandData::ParseFaceOpponentOnEnd(TEXT(" FALSE "), bFace) && !bFace);
	TestTrue(TEXT("TRUE 合法且開啟"), TndaCommandData::ParseFaceOpponentOnEnd(TEXT("TRUE"), bFace) && bFace);
	for (const TCHAR* Invalid : { TEXT("true"), TEXT("1"), TEXT("YES"), TEXT("TRUE,") })
	{
		TestFalse(*FString::Printf(TEXT("拒絕非法 FaceOpponentOnEnd '%s'"), Invalid), TndaCommandData::ParseFaceOpponentOnEnd(Invalid, bFace));
	}

	const FString Csv = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("1,基本攻擊,X,AM_Attack_01,1,0,None,1,hand_r,head,\"4,3\",,\n")
		TEXT("3,第二攻擊,Y,AM_Attack_02,1,0,None,3,hand_l,head,,TRUE,TRUE\n")
		TEXT("4,連段二段,X,AM_Attack_02,1,100,None,3,hand_l,head,5,FALSE,\n")
		TEXT("5,連段三段,X,AM_Attack_01,1,100,None,1,hand_r,head,,FALSE,\n");
	const FString SourcePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week11Opener.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SourcePath), true);
	if (!TestTrue(TEXT("建立隔離來源"), FFileHelper::SaveStringToFile(Csv, *SourcePath))) { return false; }
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*SourcePath); };
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());
	Table->RowStruct = FTndaCommandRow::StaticStruct();
	Table->ImportKeyField = TEXT("ID");
	Table->AssetImportData->Update(SourcePath);
	if (!TestEqual(TEXT("十三欄原生匯入成功"), Table->CreateTableFromCSVString(Csv).Num(), 0)) { return false; }
	TStrongObjectPtr<UTndaCommandReader> Reader(NewObject<UTndaCommandReader>());
	TArray<FString> Errors;
	TestTrue(TEXT("三段連段資料合法"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("沒有錯誤"), Errors.IsEmpty());

	{
		UTndaDataTableSettings* Settings = GetMutableDefault<UTndaDataTableSettings>();
		const auto Registrations = Settings->Tables;
		Settings->Tables = { { TEXT("Command"), Table.Get() } };
		TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
		GameInstance->Init();
		ON_SCOPE_EXIT { GameInstance->Shutdown(); Settings->Tables = Registrations; };
		FTndaCommand Current;
		FTndaCommand Next;
		// ID 4／5 的 Priority 較高，若起手資格沒有生效會先被選中。
		TestTrue(TEXT("待機按 X 可起手"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Current));
		TestEqual(TEXT("待機按 X 只選到 ID 1"), Current.Id, 1);
		TestTrue(TEXT("ID 1 可起手"), Current.bOpener);
		TestTrue(TEXT("ID 1 窗口內按 X 接 ID 4"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("X"), {}, Current.Link, Next));
		TestEqual(TEXT("接招不看起手資格"), Next.Id, 4);
		TestFalse(TEXT("ID 4 沒有起手資格"), Next.bOpener);
		TestTrue(TEXT("ID 1 窗口內按 Y 仍接 ID 3"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("Y"), {}, Current.Link, Next));
		TestEqual(TEXT("X→Y 分支保留"), Next.Id, 3);
		TestTrue(TEXT("ID 3 讀到 FaceOpponentOnEnd=TRUE"), Next.bFaceOpponentOnEnd);
		TestFalse(TEXT("ID 1 留空為關閉"), Current.bFaceOpponentOnEnd);
		TestTrue(TEXT("ID 4 接 ID 5"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("X"), {}, TArray<int32>{5}, Next));
		TestEqual(TEXT("第三段是 ID 5"), Next.Id, 5);
		TestTrue(TEXT("ID 5 沒有後續"), Next.Link.IsEmpty());
		TestFalse(TEXT("ID 5 之後不再接段"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("X"), {}, Next.Link, Current));

		TArray<FTndaCommand> Candidates;
		TestTrue(TEXT("起手候選可查詢"), UTndaCommandReader::GetCommandCandidates(GameInstance.Get(), Candidates));
		TArray<int32> Ids;
		for (const FTndaCommand& Candidate : Candidates) { Ids.Add(Candidate.Id); }
		Ids.Sort();
		TestTrue(TEXT("CPU 起手候選不含沒有起手資格的招式"), Ids == TArray<int32>({1, 3}));
		const TArray<int32> Link = {4, 3};
		TestTrue(TEXT("後續候選可查詢"), UTndaCommandReader::GetCommandCandidates(GameInstance.Get(), Candidates, &Link));
		Ids.Reset();
		for (const FTndaCommand& Candidate : Candidates) { Ids.Add(Candidate.Id); }
		Ids.Sort();
		TestTrue(TEXT("後續候選包含沒有起手資格的招式"), Ids == TArray<int32>({3, 4}));

		// 更新通知後下一次選招使用新起手資格；已取得的副本不被改寫。
		TestTrue(TEXT("更新前取得 ID 4 副本"), UTndaCommandReader::TrySelectLinkedCommand(GameInstance.Get(), TEXT("X"), {}, TArray<int32>{4}, Current));
		const FTndaCommandRow SecondOriginal = *Table->FindRow<FTndaCommandRow>(TEXT("4"), TEXT("Opener fixture"));
		FTndaCommandRow Promoted = SecondOriginal;
		Promoted.Opener = TEXT("TRUE");
		Table->AddRow(TEXT("4"), Promoted);
		Table->OnDataTableChanged().Broadcast();
		TestTrue(TEXT("更新後待機按 X 仍可起手"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Next));
		TestEqual(TEXT("改為可起手後高優先度的 ID 4 勝出"), Next.Id, 4);
		TestFalse(TEXT("更新前的副本保持不可起手"), Current.bOpener);
		Table->AddRow(TEXT("4"), SecondOriginal);
		Table->OnDataTableChanged().Broadcast();
		TestTrue(TEXT("還原後待機按 X"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Next));
		TestEqual(TEXT("還原後又只選到 ID 1"), Next.Id, 1);
	}

	const FTndaCommandRow Third = *Table->FindRow<FTndaCommandRow>(TEXT("5"), TEXT("Opener fixture"));
	FTndaCommandRow Broken = Third;
	Broken.Opener = TEXT("yes");
	Table->AddRow(TEXT("5"), Broken);
	Errors.Reset();
	TestFalse(TEXT("非法 Opener 使整表失敗"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("錯誤定位 Opener 欄"), Errors.ContainsByPredicate([](const FString& Error) { return Error.Contains(TEXT("Field=Opener:")); }));
	Table->AddRow(TEXT("5"), Third);
	FTndaCommandRow BrokenFace = Third;
	BrokenFace.FaceOpponentOnEnd = TEXT("yes");
	Table->AddRow(TEXT("5"), BrokenFace);
	Errors.Reset();
	TestFalse(TEXT("非法 FaceOpponentOnEnd 使整表失敗"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("錯誤定位 FaceOpponentOnEnd 欄"), Errors.ContainsByPredicate([](const FString& Error) { return Error.Contains(TEXT("Field=FaceOpponentOnEnd:")); }));
	Table->AddRow(TEXT("5"), Third);

	// 孤立的非起手招式永遠無法使用，但屬於作者編輯中的暫態，只警告不阻擋匯入。
	FTndaCommandRow Second = *Table->FindRow<FTndaCommandRow>(TEXT("4"), TEXT("Opener fixture"));
	Second.Link.Empty();
	Table->AddRow(TEXT("4"), Second);
	AddExpectedMessagePlain(TEXT("Row=5 沒有起手資格"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Errors.Reset();
	TestTrue(TEXT("孤立非起手招式不阻擋匯入"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("孤立非起手招式不算錯誤"), Errors.IsEmpty());
	return true;
}

#endif
