// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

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
	FTndaCommandSelectionTest,
	"TndaFighter.DataTable.CommandSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 從原生 CSV 產生資料表，經正式 GI 入口驗證排序、無匹配、副本與通知後的選招行為。 */
bool FTndaCommandSelectionTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Command Row CameraShot 預設為 None"), FTndaCommandRow().CameraShot, ECombatCameraShot::None);
	TestEqual(TEXT("整理後招式 CameraShot 預設為 None"), FTndaCommand().CameraShot, ECombatCameraShot::None);

	// 本測試只登記 Command，不登記 Damage，因此不觸發跨表檢查；Damage／Hitbox／Hurtboxes 只需通過單表格式。
	const FString Csv = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("10,前方,\"6,X\",AM_Attack_01,1,0,None,2,hand_r,\"head,pelvis\",,,\n")
		TEXT("2,上方,\"8,X\",AM_Attack_02,0.75,0,None,1,foot_r,\"head,pelvis,calf_l,calf_r\",,,\n")
		TEXT("1,優先單鍵,X,AM_Attack_03,1,10,None,1,hand_l,head,,,\n")
		TEXT("20,第二攻擊,Y,AM_Attack_02,1,0,UpperBodyCloseUp,3,hand_l,\"head,pelvis,calf_l,calf_r\",,,\n")
		TEXT("30,重複單鍵,X,AM_Attack_01,1,0,None,1,hand_r,\"head,pelvis,calf_l,calf_r\",,,\n");
	const FString SourcePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week06Selection.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SourcePath), true);
	if (!TestTrue(TEXT("建立隔離的正式來源格式 fixture"), FFileHelper::SaveStringToFile(Csv, *SourcePath)))
	{
		return false;
	}
	UTndaDataTableSettings* Settings = GetMutableDefault<UTndaDataTableSettings>();
	const auto SavedRegistrations = Settings->Tables;
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());
	Table->RowStruct = FTndaCommandRow::StaticStruct();
	Table->ImportKeyField = TEXT("ID");
	Table->AssetImportData->Update(SourcePath);
	TestEqual(TEXT("原生 CSV 匯入沒有錯誤"), Table->CreateTableFromCSVString(Csv).Num(), 0);
	Settings->Tables = { { TEXT("Command"), Table.Get() } };
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	GameInstance->Init();
	ON_SCOPE_EXIT
	{
		GameInstance->Shutdown();
		Settings->Tables = SavedRegistrations;
		IFileManager::Get().Delete(*SourcePath);
	};
	FTndaCommand Selected;
	const auto ExpectCandidates = [&](TArray<int32> ExpectedIds)
	{
		TArray<FTndaCommand> Candidates;
		TestTrue(TEXT("有效整表可查候選"), UTndaCommandReader::GetCommandCandidates(GameInstance.Get(), Candidates));
		TArray<int32> ActualIds;
		for (const FTndaCommand& Candidate : Candidates)
		{
			ActualIds.Add(Candidate.Id);
			FTndaCommand RoundTrip;
			const TArray<int32> Directions = Candidate.Direction == 0 ? TArray<int32>{} : TArray<int32>{Candidate.Direction};
			TestTrue(TEXT("每個候選可經正式 selector 選回自身"),
				UTndaCommandReader::TrySelectCommand(GameInstance.Get(), Candidate.Attack, Directions, RoundTrip) && RoundTrip.Id == Candidate.Id);
		}
		ActualIds.Sort();
		ExpectedIds.Sort();
		TestTrue(TEXT("唯一 ID 恰一個等權候選位置，遮蔽列不參與"), ActualIds == ExpectedIds);
		TestFalse(TEXT("失效 GI 不回退候選"), UTndaCommandReader::GetCommandCandidates(nullptr, Candidates));
		TestTrue(TEXT("失敗清空前次結果"), Candidates.IsEmpty());
	};
	ExpectCandidates({1, 20});
	const auto Select = [&](FName Attack, const TArray<int32>& Directions, int32 ExpectedId)
	{
		const bool bSelected = UTndaCommandReader::TrySelectCommand(GameInstance.Get(), Attack, Directions, Selected);
		TestTrue(TEXT("有效輸入有候選"), bSelected);
		if (bSelected) { TestEqual(TEXT("選中指定數值 ID"), Selected.Id, ExpectedId); }
	};
	Select(TEXT("X"), {6}, 1);
	TestEqual(TEXT("Title 保存作者名稱"), Selected.Title, FString(TEXT("優先單鍵")));
	TestEqual(TEXT("副本保存 Damage ID"), Selected.DamageId, 1);
	TestEqual(TEXT("副本保存 Hitbox 骨骼名"), Selected.Hitbox, FName(TEXT("hand_l")));
	TestTrue(TEXT("單一 Hurtbox 不需引號也能解析"), Selected.Hurtboxes == TArray<FName>{ FName(TEXT("head")) });
	FTndaCommandRow Single = *Table->FindRow<FTndaCommandRow>(TEXT("1"), TEXT("Selection fixture"));
	Single.Priority = 0;
	Table->AddRow(TEXT("1"), Single);
	ExpectCandidates({1, 2, 10, 20});
	// 來源仍為合法的 Priority=10；尚未 Reimport 的來源內容不能覆蓋 DataTable 的暫時編輯。
	Select(TEXT("X"), {6}, 10);
	TestEqual(TEXT("同優先度組合勝過單鍵"), Selected.Keys, FString(TEXT("6,X")));
	TestTrue(TEXT("引號清單依 CSV 順序解析"), Selected.Hurtboxes == TArray<FName>{ FName(TEXT("head")), FName(TEXT("pelvis")) });
	Select(TEXT("X"), {6, 8}, 2);
	TestEqual(TEXT("斜向同時符合時按數值 ID 比較 2 與 10"), Selected.Keys, FString(TEXT("8,X")));
	const FTndaCommand Before = Selected;
	Select(TEXT("X"), {}, 1);
	Select(TEXT("Y"), {4, 2}, 20);
	TestEqual(TEXT("選招保存 CameraShot"), Selected.CameraShot, ECombatCameraShot::UpperBodyCloseUp);
	TestFalse(TEXT("未知攻擊沒有候選"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("Z"), {}, Selected));
	TestNull(TEXT("查找失敗清空先前結果"), Selected.Montage.Get());
	Table->RemoveRow(TEXT("1"));
	Table->RemoveRow(TEXT("30"));
	ExpectCandidates({2, 10, 20});
	Single.Keys = TEXT("4,X");
	Table->AddRow(TEXT("5"), Single);
	ExpectCandidates({2, 5, 10, 20});
	TestFalse(TEXT("只有方向招且未按方向時沒有備援招式"), UTndaCommandReader::TrySelectCommand(GameInstance.Get(), TEXT("X"), {}, Selected));
	FTndaCommandRow Up = *Table->FindRow<FTndaCommandRow>(TEXT("2"), TEXT("Selection fixture"));
	Up.Montage = TEXT("AM_Attack_03");
	Up.PlayRate = 1.5f;
	Table->AddRow(TEXT("2"), Up);
	Table->OnDataTableChanged().Broadcast();
	Table->OnDataTableChanged().Broadcast();
	Select(TEXT("X"), {6, 8}, 2);
	TestEqual(TEXT("通知後下一次選招取得新倍率"), Selected.PlayRate, 1.5f);
	TestTrue(TEXT("下一次選招取得新 Montage"), Selected.Montage != Before.Montage);
	TestEqual(TEXT("下一次選招取得新 CameraShot"), Selected.CameraShot, ECombatCameraShot::None);
	TestEqual(TEXT("舊資料副本倍率不變"), Before.PlayRate, 0.75f);
	TestEqual(TEXT("舊資料副本 ID 不變"), Before.Id, 2);
	TestEqual(TEXT("舊資料副本 CameraShot 不變"), Before.CameraShot, ECombatCameraShot::None);
	const FString Reordered = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("2,上方,\"8,X\",AM_Attack_03,1.5,0,UpperBodyCloseUp,1,foot_r,\"head,pelvis,calf_l,calf_r\",,,\n")
		TEXT("10,前方,\"6,X\",AM_Attack_01,1,0,None,2,hand_r,\"head,pelvis\",,,\n");
	TestTrue(TEXT("更新隔離來源"), FFileHelper::SaveStringToFile(Reordered, *SourcePath));
	TestEqual(TEXT("重排列序的原生匯入成功"), Table->CreateTableFromCSVString(Reordered).Num(), 0);
	Select(TEXT("X"), {6, 8}, 2);
	TestEqual(TEXT("Reimport 後下一次選招取得新 CameraShot"), Selected.CameraShot, ECombatCameraShot::UpperBodyCloseUp);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaCommandFormalCrossOverTest,
	"TndaFighter.DataTable.CommandFormalCrossOver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 以專案正式登記的 DT_Command／DT_Damage（含跨表檢查）確認越頂的選招與無傷害資料；不修改或儲存任何資產。 */
bool FTndaCommandFormalCrossOverTest::RunTest(const FString& Parameters)
{
	// 正式登記由 DefaultGame.ini 提供；本測試不改 Settings，GameInstance 初始化時就走與 PIE 相同的整表準備與跨表檢查。
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	GameInstance->Init();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	FTndaCommand Selected;
	const auto Select = [&](FName Attack, const TArray<int32>& Directions, int32 ExpectedId)
	{
		const bool bSelected = UTndaCommandReader::TrySelectCommand(GameInstance.Get(), Attack, Directions, Selected);
		TestTrue(*FString::Printf(TEXT("%s 方向 %d 有候選"), *Attack.ToString(), Directions.IsEmpty() ? 0 : Directions[0]), bSelected);
		if (bSelected) { TestEqual(*FString::Printf(TEXT("%s 方向 %d 選中 ID %d"), *Attack.ToString(), Directions.IsEmpty() ? 0 : Directions[0], ExpectedId), Selected.Id, ExpectedId); }
	};
	Select(TEXT("X"), {6}, 2);
	Select(TEXT("Y"), {}, 3);
	Select(TEXT("Y"), {6}, 6);
	TestEqual(TEXT("越頂 Title"), Selected.Title, FString(TEXT("越頂")));
	TestTrue(TEXT("越頂是無傷害招式"), Selected.bNoDamage);
	TestTrue(TEXT("越頂沒有 Hitbox"), Selected.Hitbox.IsNone());
	TestTrue(TEXT("越頂沒有 Hurtboxes"), Selected.Hurtboxes.IsEmpty());
	// ADR-0009：越頂越過後可接右腳踢頭；Link 只列 ID 2。
	TestEqual(TEXT("越頂的合法後續招式只有 ID 2"), Selected.Link, TArray<int32>{2});
	TestTrue(TEXT("越頂可起手"), Selected.bOpener);
	TestEqual(TEXT("越頂使用 AM_CrossOver"), GetNameSafe(Selected.Montage), FString(TEXT("AM_CrossOver")));
	// CPU 以同一份候選清單等機率抽起手；越頂必須在其中，且與其他起手各佔一個位置。
	TArray<FTndaCommand> Candidates;
	TestTrue(TEXT("正式表可查起手候選"), UTndaCommandReader::GetCommandCandidates(GameInstance.Get(), Candidates));
	TestTrue(TEXT("越頂在 CPU 起手候選中"), Candidates.ContainsByPredicate([](const FTndaCommand& Command) { return Command.Id == 6; }));
	return true;
}

#endif
