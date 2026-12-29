// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingGameMode.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaDataTableSettings.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Editor.h"
#include "Tests/AutomationEditorCommon.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingCpuComboChainTest, "TndaFighter.Fighting.Cpu.ComboChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 在正式 Fight 內同步執行原隔離 fixture，未開戰時不繞過共同資格。 */
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FFightingCpuChainRoundCommand, TFunction<void(bool)>, Run);

bool FFightingCpuChainRoundCommand::Update()
{
	UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
	const AFightingGameMode* Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
	if (IsValid(Mode) && Mode->IsRoundFight()) { Run(true); return true; }
	if (FPlatformTime::Seconds() - StartTime > 20.0) { Run(false); return true; }
	return false;
}

/** Week 11：CPU 攻擊組沿 Link 一路銜接 1→4→5；每招各有一次後續機會，第三段重用第一段 Montage 也不被跳過。
 * 等正式 PIE Fight 後使用臨時 CPU Blueprint 與 Reader，手動定位 instance 到窗口，不模擬 StateTree。 */
bool FFightingCpuComboChainTest::RunTest(const FString& Parameters)
{
	if (Parameters != TEXT("InPIE"))
	{
		if (!GEditor || GEditor->PlayWorld) { AddError(TEXT("CPU ComboChain 需要已停止 PIE 的 stage1 Editor")); return false; }
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
		ADD_LATENT_AUTOMATION_COMMAND(FFightingCpuChainRoundCommand([this](bool bReady)
		{
			if (bReady) { RunTest(TEXT("InPIE")); }
			else { AddError(TEXT("CPU ComboChain 等待正式 Fight 逾時")); }
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		return true;
	}
	UWorld* World = GEditor->PlayWorld;
	TSet<AActor*> OriginalActors;
	for (TActorIterator<AActor> It(World); It; ++It) { OriginalActors.Add(*It); }
	UGameInstance* OriginalGameInstance = World->GetGameInstance();
	const FString Csv = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("1,基本攻擊,X,AM_Attack_01,1,0,None,1,hand_r,pelvis,4,,\n")
		TEXT("4,連段二段,X,AM_Attack_02,1,0,None,3,hand_l,pelvis,5,FALSE,\n")
		TEXT("5,連段三段,X,AM_Attack_01,1,0,None,1,hand_r,pelvis,,FALSE,\n");
	const FString SourcePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week11CpuChain.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SourcePath), true);
	FFileHelper::SaveStringToFile(Csv, *SourcePath);
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());
	Table->RowStruct = FTndaCommandRow::StaticStruct();
	Table->ImportKeyField = TEXT("ID");
	Table->AssetImportData->Update(SourcePath);
	Table->CreateTableFromCSVString(Csv);
	UTndaDataTableSettings* Settings = GetMutableDefault<UTndaDataTableSettings>();
	const auto Registrations = Settings->Tables;
	Settings->Tables = {{TEXT("Command"), Table.Get()}};
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	GameInstance->Init();
	World->SetGameInstance(GameInstance.Get());
	ON_SCOPE_EXIT
	{
		for (TActorIterator<AActor> It(World); It; ++It) { if (!OriginalActors.Contains(*It)) { It->Destroy(); } }
		World->SetGameInstance(OriginalGameInstance);
		GameInstance->Shutdown();
		Settings->Tables = Registrations;
		IFileManager::Get().Delete(*SourcePath);
	};
	UClass* CpuClass = LoadClass<AFightingCharacter>(nullptr, TEXT("/Game/Fighting/Blueprints/BP_FightingCpuCharacter.BP_FightingCpuCharacter_C"));
	if (!TestNotNull(TEXT("CPU Blueprint 可載入"), CpuClass)) { return false; }
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AFightingCpuCharacter* Cpu = World->SpawnActor<AFightingCpuCharacter>(CpuClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
	AFightingCharacter* Other = World->SpawnActor<AFightingCharacter>(CpuClass, FVector(0, 500, 0), FRotator::ZeroRotator, SpawnParameters);
	if (!TestNotNull(TEXT("建立 CPU"), Cpu) || !TestNotNull(TEXT("建立對手"), Other)) { return false; }
	Cpu->SpawnDefaultController();
	Cpu->SetOpponent(Other);
	Other->SetOpponent(Cpu);
	Cpu->NotifyMatchReady();
	Cpu->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Cpu->GetMesh()->InitAnim(true);

	if (!TestEqual(TEXT("CPU 自主起手"), Cpu->TryStartAIAttack(), EFightingCommandResult::Started)) { return false; }
	TestEqual(TEXT("起手候選只有可起手的 ID 1"), Cpu->CurrentAttack.Id, 1);
	const uint64 Group = Cpu->GetAttackSequenceSerial();
	const auto AdvanceToLinkWindow = [Cpu]()
	{
		Cpu->GetAttackInstance()->SetPosition(Cpu->AttackTiming.Enable + 0.01f);
		Cpu->TrySubmitAIFollowup();
	};
	AdvanceToLinkWindow();
	TestEqual(TEXT("第一段窗口接第二段"), Cpu->CurrentAttack.Id, 4);
	AdvanceToLinkWindow();
	TestEqual(TEXT("第二段窗口仍可接第三段"), Cpu->CurrentAttack.Id, 5);
	TestEqual(TEXT("第三段重用 AM_Attack_01 仍接上"), GetNameSafe(Cpu->CurrentAttack.Montage), FString(TEXT("AM_Attack_01")));
	TestEqual(TEXT("三段屬於同一攻擊組"), Cpu->GetAttackSequenceSerial(), Group);
	AdvanceToLinkWindow();
	TestEqual(TEXT("第三段沒有後續，攻擊組停在 ID 5"), Cpu->CurrentAttack.Id, 5);
	return true;
}

#endif
