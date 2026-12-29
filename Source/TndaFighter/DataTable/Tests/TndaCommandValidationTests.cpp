// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DataTable/TndaCommandReader.h"
#include "DataTable/TndaCommandValidation.h"
#include "Animation/AnimMontage.h"
#include "Animation/Skeleton.h"
#include "EditorFramework/AssetImportData.h"
#include "Fighting/FightingAirborneArcNotifyState.h"
#include "Fighting/FightingCommandLinkNotify.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaCommandValidationTest,
	"TndaFighter.DataTable.CommandValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 用隔離來源與暫態 Montage 驗證完整錯誤矩陣，絕不覆寫正式 CSV 或動畫資產。 */
bool FTndaCommandValidationTest::RunTest(const FString& Parameters)
{
	const FString Header = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n");
	const FString ValidRow = TEXT("1,測試,X,AM_Attack_01,1,0,None,1,hand_r,\"head,pelvis\",,,\n");
	const FString SourcePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week06Validation.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SourcePath), true);
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*SourcePath); };
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());
	Table->RowStruct = FTndaCommandRow::StaticStruct();
	Table->ImportKeyField = TEXT("ID");
	Table->AssetImportData->Update(SourcePath);
	Table->CreateTableFromCSVString(Header + ValidRow);
	TStrongObjectPtr<UTndaCommandReader> Reader(NewObject<UTndaCommandReader>());
	const auto HasField = [](const TArray<FString>& Errors, const FString& Field)
	{
		return Errors.ContainsByPredicate([&Field](const FString& Error) { return Error.Contains(TEXT("Field=") + Field + TEXT(":")); });
	};
	const auto CheckSource = [&](const FString& Csv, const FString& Field)
	{
		TestTrue(TEXT("寫入隔離的 CSV 案例"), FFileHelper::SaveStringToFile(Csv, *SourcePath));
		TArray<FString> Errors;
		TestFalse(TEXT("來源錯誤使整表準備失敗"), Reader->Prepare(Table.Get(), Errors));
		TestTrue(*FString::Printf(TEXT("來源錯誤定位欄位 %s"), *Field), HasField(Errors, Field));
	};
	// 模擬試算表保持檔案開啟供編輯：持有寫入權，但仍允許其他程序讀取。
	TestTrue(TEXT("寫入共享讀取案例"), FFileHelper::SaveStringToFile(Header + ValidRow, *SourcePath));
	{
		TUniquePtr<IFileHandle> Spreadsheet(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*SourcePath, true, true));
		if (!TestNotNull(TEXT("試算表寫入控制代碼可開啟"), Spreadsheet.Get())) { return false; }
		TArray<FString> SharedErrors;
		TestTrue(TEXT("試算表保持 CSV 開啟時仍可準備整表"), Reader->Prepare(Table.Get(), SharedErrors));
		TestTrue(TEXT("共享讀取不得誤報 Source 錯誤"), SharedErrors.IsEmpty());
	}
	TestTrue(TEXT("寫入共享讀取的非法欄位案例"), FFileHelper::SaveStringToFile(Header + TEXT("1,測試,X,AM_Attack_01,1,bad,None,1,hand_r,head,,,\n"), *SourcePath));
	{
		TUniquePtr<IFileHandle> Spreadsheet(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*SourcePath, true, true));
		if (!TestNotNull(TEXT("非法內容案例保持 CSV 開啟"), Spreadsheet.Get())) { return false; }
		TArray<FString> SharedErrors;
		TestFalse(TEXT("共享讀取仍拒絕非法欄位"), Reader->Prepare(Table.Get(), SharedErrors));
		TestTrue(TEXT("錯誤定位 Priority 而非 Source"), HasField(SharedErrors, TEXT("Priority")) && !HasField(SharedErrors, TEXT("Source")));
	}
	CheckSource(TEXT("ID,Title\n1,測試\n"), TEXT("Header"));
	CheckSource(TEXT("id,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n") + ValidRow, TEXT("ID"));
	CheckSource(TEXT("ID,Title,Keys,Montage,PlayRate,Priority\n1,測試,X,AM_Attack_01,1,0\n"), TEXT("Header"));
	CheckSource(Header + TEXT("1,少欄,X,AM_Attack_01,1,0,None,1,hand_r\n"), TEXT("CSV"));
	CheckSource(Header + TEXT("1,\"未閉合,X,AM_Attack_01,1,0,None,1,hand_r,head,,,\n"), TEXT("CSV"));
	CheckSource(Header + ValidRow + ValidRow, TEXT("ID"));
	for (const TCHAR* Id : { TEXT("01"), TEXT("+1"), TEXT("1abc"), TEXT("2147483648"), TEXT("-2147483649") })
	{
		CheckSource(Header + FString::Printf(TEXT("%s,測試,X,AM_Attack_01,1,0,None,1,hand_r,head,,,\n"), Id), TEXT("ID"));
	}
	for (const TCHAR* Priority : { TEXT("1abc"), TEXT("2147483648"), TEXT("-2147483649"), TEXT("") })
	{
		CheckSource(Header + FString::Printf(TEXT("1,測試,X,AM_Attack_01,1,%s,None,1,hand_r,head,,,\n"), Priority), TEXT("Priority"));
	}
	for (const TCHAR* Rate : { TEXT("0"), TEXT("-1"), TEXT("nan"), TEXT("inf"), TEXT("1abc"), TEXT("1e"), TEXT("1e1000"), TEXT("1e-1000"), TEXT("") })
	{
		CheckSource(Header + FString::Printf(TEXT("1,測試,X,AM_Attack_01,%s,0,None,1,hand_r,head,,,\n"), Rate), TEXT("PlayRate"));
	}
	for (const TCHAR* CameraShot : { TEXT("none"), TEXT(" UpperBodyCloseUp"), TEXT("上半身特寫"), TEXT("ECombatCameraShot_MAX"), TEXT("UnknownShot"), TEXT("") })
	{
		CheckSource(Header + FString::Printf(TEXT("1,測試,X,AM_Attack_01,1,0,%s,1,hand_r,head,,,\n"), CameraShot), TEXT("CameraShot"));
	}
	// Damage 是 ID 參照，原文必須是標準 int32；原生匯入會把非法文字靜默轉成 0，所以只能從來源抓。
	for (const TCHAR* Damage : { TEXT("01"), TEXT("+1"), TEXT("1abc"), TEXT("2147483648"), TEXT("") })
	{
		CheckSource(Header + FString::Printf(TEXT("1,測試,X,AM_Attack_01,1,0,None,%s,hand_r,head,,,\n"), Damage), TEXT("Damage"));
	}
	// 無傷害招式：Hitbox 與 Hurtboxes 同時留空時 Damage 也必須留空；只留空一部分仍依原欄位規則報錯（上方 Damage 空白案例）。
	CheckSource(Header + TEXT("1,越頂,\"6,Y\",AM_Attack_01,1,0,None,1,,,,,\n"), TEXT("Damage"));
	const auto PrepareCsv = [&](const FString& Csv, TArray<FString>& OutErrors)
	{
		TestTrue(TEXT("寫入隔離的 CSV 案例"), FFileHelper::SaveStringToFile(Csv, *SourcePath));
		Table->CreateTableFromCSVString(Csv);
		OutErrors.Reset();
		return Reader->Prepare(Table.Get(), OutErrors);
	};
	{
		// 三欄一起留空的列本身合法；此處借用有 Damage Notify 的正式 Montage，所以只應在 Notify 種類不符時失敗。
		TArray<FString> NoDamageErrors;
		TestFalse(TEXT("無傷害列搭配有傷害 Montage 拒絕"), PrepareCsv(Header + TEXT("1,越頂,\"6,Y\",AM_Attack_01,1,0,None,,,,,,\n"), NoDamageErrors));
		TestTrue(TEXT("Notify 種類不符定位 Notify"), HasField(NoDamageErrors, TEXT("Notify")));
		TestFalse(TEXT("三欄同時留空不誤報 Damage"), HasField(NoDamageErrors, TEXT("Damage")));
		TestFalse(TEXT("三欄同時留空不誤報 Hitbox"), HasField(NoDamageErrors, TEXT("Hitbox")));
		TestFalse(TEXT("三欄同時留空不誤報 Hurtboxes"), HasField(NoDamageErrors, TEXT("Hurtboxes")));
		TestFalse(TEXT("空 Link 不誤報"), HasField(NoDamageErrors, TEXT("Link")));
		// 無傷害招式可填 Link（ADR-0009），但列的 Link 與 Montage 的三種 CommandLink Notify 必須同時有或同時無；
		// 正式 AM_CrossOver 帶三個標記，所以填 Link=2 合法、留空反而拒絕。
		TestTrue(TEXT("無傷害招式填 Link 且 Montage 帶標記合法"), PrepareCsv(Header + TEXT("1,越頂,\"6,Y\",AM_CrossOver,1,0,None,,,,2,,\n2,測試,X,AM_Attack_02,1,0,None,1,hand_r,head,,,\n"), NoDamageErrors));
		TestTrue(TEXT("合法組合不列錯"), NoDamageErrors.IsEmpty());
		TestFalse(TEXT("Montage 帶標記但列 Link 留空拒絕"), PrepareCsv(Header + TEXT("1,越頂,\"6,Y\",AM_CrossOver,1,0,None,,,,,,\n2,測試,X,AM_Attack_02,1,0,None,1,hand_r,head,,,\n"), NoDamageErrors));
		TestTrue(TEXT("標記與列不一致定位 Link"), HasField(NoDamageErrors, TEXT("Link")));
		// 無傷害招式只能起手：其他招式的 Link 指向它也必須拒絕（不同 Montage、不成環，只剩這條規則會擋）。
		TestFalse(TEXT("有傷害招式接入無傷害招式拒絕"), PrepareCsv(Header + TEXT("1,越頂,\"6,Y\",AM_Attack_01,1,0,None,,,,,,\n2,測試,X,AM_Attack_02,1,0,None,1,hand_r,head,1,,\n"), NoDamageErrors));
		TestTrue(TEXT("接入無傷害招式定位 Link"), NoDamageErrors.ContainsByPredicate([](const FString& Error) { return Error.StartsWith(TEXT("Row=2 Field=Link")); }));
		Table->CreateTableFromCSVString(Header + ValidRow);
	}
	IFileManager::Get().Delete(*SourcePath);
	TArray<FString> Errors;
	TestFalse(TEXT("遺失來源無法準備"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("遺失來源定位 Source"), HasField(Errors, TEXT("Source")));
	FFileHelper::SaveStringToFile(Header + ValidRow, *SourcePath);
	Table->ImportKeyField.Empty();
	Errors.Reset();
	TestFalse(TEXT("未指定 ID key 拒絕準備"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("ImportKeyField 定位"), HasField(Errors, TEXT("ImportKeyField")));
	Table->ImportKeyField = TEXT("ID");
	FTndaCommandRow Row = *Table->FindRow<FTndaCommandRow>(TEXT("1"), TEXT("Validation fixture"));
	Row.CameraShot = static_cast<ECombatCameraShot>(255);
	Table->AddRow(TEXT("1"), Row);
	Errors.Reset();
	TestFalse(TEXT("正式來源合法時仍拒絕 Editor 內損壞的 CameraShot enum"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("DataTable Row 無效 enum 正確定位 CameraShot"), HasField(Errors, TEXT("CameraShot")));
	Row.CameraShot = ECombatCameraShot::None;
	for (const TCHAR* Keys : { TEXT("X,Y"), TEXT("6,8,X"), TEXT("X,6"), TEXT("5,X"), TEXT("x"), TEXT("") })
	{
		Row.Keys = Keys;
		Table->AddRow(TEXT("1"), Row);
		Errors.Reset();
		TestFalse(TEXT("非法 Keys 不自動修復"), Reader->Prepare(Table.Get(), Errors));
		TestTrue(TEXT("非法 Keys 定位"), HasField(Errors, TEXT("Keys")));
	}
	// 判定部位是字串欄，匯入不會遺失原文，因此從 Row 檢查；大小寫、未知 token、空清單、重複與尾隨逗號都拒絕。
	for (const TCHAR* Hitbox : { TEXT(""), TEXT("Hand_R"), TEXT("hand_x"), TEXT("hand_r,hand_l"), TEXT("head") })
	{
		Row.Hitbox = Hitbox;
		Table->AddRow(TEXT("1"), Row);
		Errors.Reset();
		TestFalse(TEXT("非法 Hitbox 不自動修復"), Reader->Prepare(Table.Get(), Errors));
		TestTrue(TEXT("非法 Hitbox 定位"), HasField(Errors, TEXT("Hitbox")));
	}
	Row.Hitbox = TEXT("hand_r");
	for (const TCHAR* Hurtboxes : { TEXT(""), TEXT("head,head"), TEXT("knee"), TEXT("head,"), TEXT(",pelvis"), TEXT("Head"), TEXT("hand_r") })
	{
		Row.Hurtboxes = Hurtboxes;
		Table->AddRow(TEXT("1"), Row);
		Errors.Reset();
		TestFalse(TEXT("非法 Hurtboxes 不自動修復"), Reader->Prepare(Table.Get(), Errors));
		TestTrue(TEXT("非法 Hurtboxes 定位"), HasField(Errors, TEXT("Hurtboxes")));
	}
	Row.Hitbox = TEXT(" foot_r ");
	Row.Hurtboxes = TEXT(" calf_r , head ");
	Row.Keys = TEXT(" 6 , X ");
	Row.Title.Empty();
	Row.Montage = TEXT("/Game/不接受路徑");
	Row.PlayRate = 0.0f;
	Table->AddRow(TEXT("1"), Row);
	Errors.Reset();
	TestFalse(TEXT("多欄同時錯誤不發佈快取"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("Title、Montage、PlayRate 都完整列出"), HasField(Errors, TEXT("Title")) && HasField(Errors, TEXT("Montage")) && HasField(Errors, TEXT("PlayRate")));
	TestFalse(TEXT("合法 token 空白不誤判"), HasField(Errors, TEXT("Keys")));
	TestFalse(TEXT("Hitbox 前後空白不誤判"), HasField(Errors, TEXT("Hitbox")));
	TestFalse(TEXT("Hurtboxes token 前後空白不誤判"), HasField(Errors, TEXT("Hurtboxes")));
	Table->EmptyTable();
	Errors.Reset();
	TestFalse(TEXT("空表拒絕準備"), Reader->Prepare(Table.Get(), Errors));
	Table->RowStruct = FTableRowBase::StaticStruct();
	Table->AddRow(TEXT("1"), FTableRowBase());
	Errors.Reset();
	TestFalse(TEXT("錯誤 RowStruct 拒絕準備"), Reader->Prepare(Table.Get(), Errors));
	TestTrue(TEXT("RowStruct 定位"), HasField(Errors, TEXT("RowStruct")));
	UAnimMontage* Original = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Attack_01.AM_Attack_01"));
	if (!TestNotNull(TEXT("正式 Montage 可載入"), Original)) { return false; }
	const auto CheckMontage = [&](const FString& Field, TFunctionRef<void(UAnimMontage*)> Change)
	{
		TStrongObjectPtr<UAnimMontage> Montage(DuplicateObject<UAnimMontage>(Original, GetTransientPackage()));
		Change(Montage.Get());
		TArray<FString> MontageErrors;
		TndaCommandValidation::ValidateMontage(Montage.Get(), TEXT("Fixture"), false, true, MontageErrors);
		TestTrue(*FString::Printf(TEXT("Montage 錯誤定位 %s"), *Field), HasField(MontageErrors, Field));
	};
	CheckMontage(TEXT("AutoBlendOut"), [](UAnimMontage* M) { M->bEnableAutoBlendOut = false; });
	CheckMontage(TEXT("Sections"), [](UAnimMontage* M) { M->CompositeSections[0].NextSectionName = M->CompositeSections[0].SectionName; });
	CheckMontage(TEXT("Sections"), [](UAnimMontage* M) { M->CompositeSections.Reset(); });
	CheckMontage(TEXT("Slots"), [](UAnimMontage* M) { M->SlotAnimTracks[0].SlotName = TEXT("WrongSlot"); });
	CheckMontage(TEXT("Slots"), [](UAnimMontage* M) { const FSlotAnimationTrack Copy = M->SlotAnimTracks[0]; M->SlotAnimTracks.Add(Copy); });
	CheckMontage(TEXT("Segments"), [](UAnimMontage* M) { M->SlotAnimTracks[0].AnimTrack.AnimSegments.Reset(); });
	CheckMontage(TEXT("SegmentRange"), [](UAnimMontage* M) { M->SlotAnimTracks[0].AnimTrack.AnimSegments[0].LoopingCount = 2; });
	// Week 11 允許裁切前後段，但取樣範圍仍不得超出 Sequence 或為空。
	CheckMontage(TEXT("SegmentRange"), [](UAnimMontage* M) { FAnimSegment& S = M->SlotAnimTracks[0].AnimTrack.AnimSegments[0]; S.AnimEndTime = S.GetAnimReference()->GetPlayLength() + 0.1f; });
	CheckMontage(TEXT("SegmentRange"), [](UAnimMontage* M) { FAnimSegment& S = M->SlotAnimTracks[0].AnimTrack.AnimSegments[0]; S.AnimEndTime = S.AnimStartTime; });
	CheckMontage(TEXT("Length"), [](UAnimMontage* M) { M->SlotAnimTracks[0].AnimTrack.AnimSegments[0].AnimEndTime = 0.5f; });
	CheckMontage(TEXT("Skeleton"), [](UAnimMontage* M) { M->SetSkeleton(NewObject<USkeleton>()); });
	CheckMontage(TEXT("RateScale"), [](UAnimMontage* M) { M->RateScale = 0.0f; });
	CheckMontage(TEXT("SegmentRate"), [](UAnimMontage* M) { M->SlotAnimTracks[0].AnimTrack.AnimSegments[0].AnimPlayRate = 0.0f; });
	// 無傷害招式的 Montage 只帶一段離地 NotifyState；列與 Montage 的種類必須一致，任一方向不符都定位 Notify。
	TStrongObjectPtr<UAnimMontage> NoDamage(DuplicateObject<UAnimMontage>(Original, GetTransientPackage()));
	NoDamage->Notifies.Reset();
	FAnimNotifyEvent& Airborne = NoDamage->Notifies.AddDefaulted_GetRef();
	Airborne.NotifyStateClass = NewObject<UFightingAirborneArcNotifyState>(NoDamage.Get());
	Airborne.SetTime(8.0f / 60.0f);
	Airborne.SetDuration(12.0f / 60.0f);
	Errors.Reset();
	TndaCommandValidation::ValidateMontage(NoDamage.Get(), TEXT("NoDamage"), true, false, Errors);
	TestTrue(TEXT("無傷害列搭配離地 Montage 合法"), Errors.IsEmpty());
	Errors.Reset();
	TndaCommandValidation::ValidateMontage(NoDamage.Get(), TEXT("NoDamage"), true, true, Errors);
	TestTrue(TEXT("無傷害列填 Link 但 Montage 沒有 Link 標記定位 Link"), HasField(Errors, TEXT("Link")));
	Errors.Reset();
	TndaCommandValidation::ValidateMontage(NoDamage.Get(), TEXT("NoDamage"), false, true, Errors);
	TestTrue(TEXT("有傷害列搭配離地 Montage 定位 Notify"), HasField(Errors, TEXT("Notify")));
	// 離地段加三種 Link 標記（ADR-0009）：列有 Link 才合法。
	TStrongObjectPtr<UAnimMontage> Linked(DuplicateObject<UAnimMontage>(NoDamage.Get(), GetTransientPackage()));
	const auto AddLink = [&Linked](UAnimNotify* Notify, float Frame)
	{
		FAnimNotifyEvent& Event = Linked->Notifies.AddDefaulted_GetRef();
		Event.Notify = Notify;
		Event.SetTime(Frame / 60.0f);
	};
	AddLink(NewObject<UFightingCommandLinkPreorderNotify>(Linked.Get()), 8.0f);
	AddLink(NewObject<UFightingCommandLinkEnableNotify>(Linked.Get()), 20.0f);
	AddLink(NewObject<UFightingCommandLinkDisableNotify>(Linked.Get()), 26.0f);
	Errors.Reset();
	TndaCommandValidation::ValidateMontage(Linked.Get(), TEXT("Linked"), true, true, Errors);
	TestTrue(TEXT("無傷害列填 Link 搭配帶標記 Montage 合法"), Errors.IsEmpty());
	Errors.Reset();
	TndaCommandValidation::ValidateMontage(Linked.Get(), TEXT("Linked"), true, false, Errors);
	TestTrue(TEXT("帶標記 Montage 但列 Link 留空定位 Link"), HasField(Errors, TEXT("Link")));
	Errors.Reset();
	TndaCommandValidation::ValidateMontage(Original, TEXT("Original"), true, false, Errors);
	TestTrue(TEXT("無傷害列搭配有傷害 Montage 定位 Notify"), HasField(Errors, TEXT("Notify")));
	Errors.Reset();
	TndaCommandValidation::ValidateMontage(Original, TEXT("Original"), false, true, Errors);
	TestTrue(TEXT("正式 Montage 未被 fixture 修改"), Errors.IsEmpty());
	return true;
}

#endif
