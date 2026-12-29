// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Fighting/FightingCharacter.h"
#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingHealthComponent.h"
#include "Fighting/FightingGameMode.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/CapsuleComponent.h"
#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaDataTableSettings.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Editor.h"
#include "Tests/AutomationEditorCommon.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingCommandHandoffTest, "TndaFighter.Fighting.CommandLink.Handoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FFightingHandoffRoundCommand, TFunction<void(bool)>, Run);

bool FFightingHandoffRoundCommand::Update()
{
	UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
	const AFightingGameMode* Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
	if (IsValid(Mode) && Mode->IsRoundFight())
	{
		Run(true);
		return true;
	}
	if (FPlatformTime::Seconds() - StartTime > 20.0)
	{
		Run(false);
		return true;
	}
	return false;
}

/** 等正式 PIE Fight，再以臨時角色、正式 AnimInstance 與 Reader 隔離接招規則；不繞過回合資格。 */
bool FFightingCommandHandoffTest::RunTest(const FString& Parameters)
{
	if (Parameters != TEXT("InPIE"))
	{
		if (!GEditor || GEditor->PlayWorld) { AddError(TEXT("Handoff 需要已停止 PIE 的 stage1 Editor")); return false; }
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
		ADD_LATENT_AUTOMATION_COMMAND(FFightingHandoffRoundCommand([this](bool bReady)
		{
			if (bReady) { RunTest(TEXT("InPIE")); }
			else { AddError(TEXT("Handoff 等待正式 Fight 逾時")); }
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		return true;
	}
	UWorld* World = GEditor->PlayWorld;
	TSet<AActor*> OriginalActors;
	for (TActorIterator<AActor> It(World); It; ++It) { OriginalActors.Add(*It); }
	UGameInstance* OriginalGameInstance = World->GetGameInstance();
	const FString Csv = TEXT("ID,Title,Keys,Montage,PlayRate,Priority,CameraShot,Damage,Hitbox,Hurtboxes,Link,Opener,FaceOpponentOnEnd\n")
		TEXT("1,Start,X,AM_Attack_01,1,0,None,1,hand_r,pelvis,3,,\n")
		TEXT("3,Next,Y,AM_Attack_02,1,0,None,3,hand_l,pelvis,,,\n");
	const FString SourcePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Week08Handoff.csv"));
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
	// 本段同步定位 Montage、不推進 World；測試角色不可因正式關卡原點碰撞而無法建立。
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AFightingCharacter* Fighter = World->SpawnActor<AFightingCharacter>(CpuClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
	AFightingCharacter* Opponent = World->SpawnActor<AFightingCharacter>(CpuClass, FVector(0, 500, 0), FRotator::ZeroRotator, SpawnParameters);
	if (!TestNotNull(TEXT("建立出招者"), Fighter) || !TestNotNull(TEXT("建立對手"), Opponent)) { return false; }
	if (AController* Controller = Fighter->GetController()) { Controller->UnPossess(); }
	TestNull(TEXT("共用入口的無 Controller 前提"), Fighter->GetController());
	Fighter->SetOpponent(Opponent);
	Fighter->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Fighter->GetMesh()->InitAnim(true);
	TestEqual(TEXT("CPU 不需 Controller 可從共同入口起 X"), Fighter->SubmitCommand(TEXT("X"), {}), EFightingCommandResult::Started);
	const uint64 AttackSequence = Fighter->GetAttackSequenceSerial();
	TestTrue(TEXT("無 CameraShot 的起手也有共同攻擊序列"), AttackSequence != 0);
	if (!TestNotNull(TEXT("起招有指定 instance"), Fighter->GetAttackInstance())) { return false; }
	// 使用精確的邊界秒數隔離判定規則；正式素材的標記另由 NotifyTiming 測試檢查。
	// 邊界以起手 Montage 長度等比縮放：Week 11 起正式 X 只有 18 幀，固定秒數會超出 instance 可定位的範圍。
	const float K = Fighter->CurrentAttack.Montage->GetPlayLength();
	FFightingAttackTiming Timing{0.2f * K, 0.3f * K, 0.5f * K, 0.6f * K, 0.8f * K, 1.0f * K};
	// 位置聚合只填前六個秒數欄；ReadMontage 讀到三種 Link 標記時才會設這個旗標，fixture 自行補上。
	Timing.bHasLinkMarkers = true;
	Fighter->AttackTiming = Timing;
	TestEqual(TEXT("Preorder 前 Y 被拒"), Fighter->SubmitCommand(TEXT("Y"), {}), EFightingCommandResult::Rejected);
	Fighter->GetAttackInstance()->SetPosition(0.3f * K);
	TestEqual(TEXT("Preorder 內 Y 已預約"), Fighter->SubmitCommand(TEXT("Y"), {6}), EFightingCommandResult::Buffered);
	const uint64 Generation = Fighter->CommandBuffer.Generation;
	TestEqual(TEXT("無效 X 不覆寫"), Fighter->SubmitCommand(TEXT("X"), {}), EFightingCommandResult::Rejected);
	TestTrue(TEXT("無效輸入不重新計時"), Fighter->CommandBuffer.Generation == Generation);
	Fighter->GetHealthComponent()->ApplyDamage(0);
	TestTrue(TEXT("零傷害清預約"), Fighter->CommandBuffer.Attack.IsNone());
	TestTrue(TEXT("受擊保留攻擊及窗口"), Fighter->IsAttacking() && Fighter->IsCommandPreorderOpen());
	TestEqual(TEXT("受擊後可以重新預約"), Fighter->SubmitCommand(TEXT("Y"), {}), EFightingCommandResult::Buffered);
	Fighter->GetHealthComponent()->ApplyDamage(10);
	TestTrue(TEXT("已歸零的命中仍清預約"), Fighter->CommandBuffer.Attack.IsNone());
	Fighter->SubmitCommand(TEXT("Y"), {4});
	// DataTable 更新走與 Reimport 相同的快取失效路徑；只修改隔離 fixture，不覆寫正式 CSV／資產。
	const FTndaCommandRow OriginalStart = *Table->FindRow<FTndaCommandRow>(TEXT("1"), TEXT("Handoff"));
	FTndaCommandRow ChangedStart = OriginalStart;
	ChangedStart.Link.Empty();
	Table->AddRow(TEXT("1"), ChangedStart);
	FTndaCommandRow ChangedNext = *Table->FindRow<FTndaCommandRow>(TEXT("3"), TEXT("Handoff"));
	ChangedNext.PlayRate = 2.0f;
	Table->AddRow(TEXT("3"), ChangedNext);
	TestTrue(TEXT("更新表格後本招 Link 快照保持"), Fighter->CurrentAttack.Link == TArray<int32>({3}));
	const auto OldOwner = Fighter->AttackAnimInstance;
	const int32 OldId = Fighter->AttackInstanceId;
	UAnimMontage* OldMontage = Fighter->CurrentAttack.Montage;
	FAnimMontageInstance* OldInstance = Fighter->GetAttackInstance();
	const float OldBlendOutTime = OldMontage->BlendOut.GetBlendTime();
	Fighter->HitCharacters.Add(Opponent);
	const FRotator Facing = Fighter->GetActorRotation();
	Fighter->GetAttackInstance()->SetPosition(0.6f * K);
	TestTrue(TEXT("Enable 可消耗並接 Y"), Fighter->ConsumeCommandBuffer());
	TestEqual(TEXT("預約交接維持共同攻擊序列"), Fighter->GetAttackSequenceSerial(), AttackSequence);
	TestEqual(TEXT("下一招 ID 3"), Fighter->CurrentAttack.Id, 3);
	TestTrue(TEXT("交接讓舊 instance 開始淡出"), OldInstance && OldInstance->IsStopped());
	TestEqual(TEXT("交接使用舊 Montage 的 Blend Out"), OldInstance ? OldInstance->GetBlendTime() : 0.0f, OldBlendOutTime);
	TestEqual(TEXT("預約只保存語意，下一招取得更新後倍率"), Fighter->CurrentAttack.PlayRate, 2.0f);
	TestTrue(TEXT("交接仍鎖定且保持朝向"), Fighter->IsAttacking() && Fighter->GetActorRotation().Equals(Facing));
	TestTrue(TEXT("每招重新計算命中集合"), Fighter->HitCharacters.IsEmpty());
	TestTrue(TEXT("新 instance 身分"), Fighter->AttackInstanceId != OldId);
	Fighter->HandleAttackEnded(OldMontage, true, OldOwner, OldId);
	Fighter->HandleAttackBlendingOut(OldMontage, true, OldOwner, OldId);
	TestTrue(TEXT("舊 End 與 Blend 不改新招"), Fighter->IsAttacking() && !Fighter->bAttackInterrupted);
	TestFalse(TEXT("同筆預約不重複消耗"), Fighter->ConsumeCommandBuffer());
	FAnimNotifyEventReference OldReference;
	OldReference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(OldId);
	FAnimNotifyEventReference NewReference;
	NewReference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Fighter->AttackInstanceId);
	Fighter->GetAttackInstance()->SetPosition(Fighter->AttackTiming.DamageBegin + 0.01f);
	Fighter->BeginActiveHitbox(Fighter->CurrentAttack.Montage, NewReference);
	TestNotNull(TEXT("新招 Damage 有效範圍可開 Hitbox"), Fighter->GetActiveHitbox());
	Fighter->CommandBuffer.Submit(TEXT("X"), {}, World->GetTimeSeconds(), true);
	const uint64 NewGeneration = Fighter->CommandBuffer.Generation;
	Fighter->EndActiveHitbox(OldMontage, OldReference);
	Fighter->BeginActiveHitbox(OldMontage, OldReference);
	Fighter->HandleCommandLinkNotify(OldMontage, OldReference);
	// 連資產參數都偽裝成新 Montage，僅 instance ID 不符仍須拒絕。
	Fighter->EndActiveHitbox(Fighter->CurrentAttack.Montage, OldReference);
	TestTrue(TEXT("舊通知不改新 Buffer、階段或 Hitbox"), Fighter->CommandBuffer.Generation == NewGeneration
		&& Fighter->AttackPhase == EFightingAttackPhase::Active && Fighter->GetActiveHitbox());
	Fighter->CurrentAttack.Link = {1};
	Fighter->GetAttackInstance()->SetPosition(Fighter->AttackTiming.Disable);
	Opponent->GetHealthComponent()->ResetToMaxHealth();
	// 連續軌跡是唯一 Gameplay 命中入口；Disable 邊界不可再建立候選，舊 Overlap 不參與結算。
	TestFalse(TEXT("恰到 Disable 不再位於 Damage 有效區間"), Fighter->AttackTiming.PhaseAt(Fighter->AttackTiming.Disable) == EFightingAttackPhase::Active);
	TestEqual(TEXT("Disable 邊界不會改變對手生命值"), Opponent->GetHealthComponent()->CurrentHealth, 100);
	Fighter->HandleCommandLinkNotify(Fighter->CurrentAttack.Montage, NewReference);
	TestTrue(TEXT("一次跨 Enable 與 Disable 不補接"), Fighter->CurrentAttack.Id == 3 && Fighter->CommandBuffer.Attack.IsNone());
	TestEqual(TEXT("恰到 Disable 為 Recovery"), Fighter->AttackPhase, EFightingAttackPhase::Recovery);
	Fighter->BeginActiveHitbox(Fighter->CurrentAttack.Montage, NewReference);
	TestNull(TEXT("晚到 Damage Begin 不開過期 Hitbox"), Fighter->GetActiveHitbox());
	FTndaCommand Invalid = Fighter->CurrentAttack;
	Invalid.Montage = nullptr;
	AddExpectedError(TEXT("invalid animation configuration"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("下一招準備失敗"), Fighter->StartAttack(TEXT("X"), Invalid, true));
	TestEqual(TEXT("準備失敗原招仍存在"), Fighter->CurrentAttack.Id, 3);
	Fighter->AttackTiming = Timing;
	Fighter->AttackPhase = EFightingAttackPhase::Startup;
	Fighter->CurrentAttack.Link = {1};
	Fighter->GetAttackInstance()->SetPosition(0.3f * K);
	Fighter->SubmitCommand(TEXT("X"), {});
	Table->RemoveRow(TEXT("1"));
	Fighter->GetAttackInstance()->SetPosition(0.6f * K);
	TestFalse(TEXT("預約後下一招消失，消耗失敗"), Fighter->ConsumeCommandBuffer());
	TestTrue(TEXT("準備失敗清該筆，原招仍收尾"), Fighter->IsAttacking() && Fighter->CurrentAttack.Id == 3 && Fighter->CommandBuffer.Attack.IsNone());
	Table->AddRow(TEXT("1"), OriginalStart);
	Fighter->UpdateAttack();
	TestEqual(TEXT("下一招恢復不自動重試"), Fighter->CurrentAttack.Id, 3);
	Fighter->GetAttackInstance()->SetPosition(0.3f * K);
	Fighter->SubmitCommand(TEXT("X"), {});
	Fighter->CancelAttack();
	TestTrue(TEXT("中斷開始清預約，淡出仍鎖定"), Fighter->CommandBuffer.Attack.IsNone() && Fighter->IsAttacking());
	TestFalse(TEXT("中斷後不開窗"), Fighter->IsCommandPreorderOpen());
	TestEqual(TEXT("取消淡出仍屬原序列"), Fighter->GetAttackSequenceSerial(), AttackSequence);
	Fighter->FinishAttack(true);
	TestEqual(TEXT("完整收尾後沒有活躍序列"), Fighter->GetAttackSequenceSerial(), uint64(0));
	TestEqual(TEXT("完整收尾回 Idle"), Fighter->AttackPhase, EFightingAttackPhase::Idle);
	TestFalse(TEXT("完整收尾解除鎖定"), Fighter->IsAttacking());
	const auto BeginBufferedAttack = [&]()
	{
		Fighter->FinishAttack(true);
		Fighter->Destroy();
		// 本測試不推進動畫更新；各清理情境使用新角色，避免前一情境待回收的淡出 instance 干擾起手。
		Fighter = World->SpawnActor<AFightingCharacter>(CpuClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
		if (!TestNotNull(TEXT("清理情境建立新角色"), Fighter)) { return false; }
		Fighter->SetOpponent(Opponent);
		Fighter->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		Fighter->GetMesh()->InitAnim(true);
		if (!TestEqual(TEXT("清理情境可重新起手"), Fighter->SubmitCommand(TEXT("X"), {}), EFightingCommandResult::Started)) { return false; }
		Fighter->GetAttackInstance()->SetPosition(Fighter->AttackTiming.Preorder + 0.01f);
		return TestEqual(TEXT("清理情境先建立預約"), Fighter->SubmitCommand(TEXT("Y"), {}), EFightingCommandResult::Buffered);
	};
	if (BeginBufferedAttack())
	{
		Fighter->ClearCommandBuffer();
		const uint64 Sequence = Fighter->GetAttackSequenceSerial();
		Fighter->GetAttackInstance()->SetPosition(Fighter->AttackTiming.Enable + 0.01f);
		TestEqual(TEXT("首次輸入已在窗口可立即 Started"), Fighter->SubmitCommand(TEXT("Y"), {}), EFightingCommandResult::Started);
		TestEqual(TEXT("窗口直接 Started 仍是同一攻擊序列"), Fighter->GetAttackSequenceSerial(), Sequence);
	}
	if (BeginBufferedAttack())
	{
		// ForceParallelUpdate 讓 Stop 的淡出委派排隊；Notify 先到，不能在收到中斷結果前接招。
		UAnimInstance* Anim = Fighter->GetMesh()->GetAnimInstance();
		Anim->UpdateAnimation(0.0f, false, UAnimInstance::EUpdateAnimationFlag::ForceParallelUpdate);
		FAnimMontageInstance* Instance = Fighter->GetAttackInstance();
		Instance->SetPosition(Fighter->AttackTiming.Enable + 0.01f);
		FAnimNotifyEventReference Reference;
		Reference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Instance->GetInstanceID());
		Instance->Stop(Fighter->CurrentAttack.Montage->BlendOut, true);
		TestFalse(TEXT("外部中斷委派尚未派送"), Fighter->bAttackInterrupted);
		Fighter->HandleCommandLinkNotify(Fighter->CurrentAttack.Montage, Reference);
		TestEqual(TEXT("外部中斷的排隊通知不能接 Y"), Fighter->CurrentAttack.Id, 1);
		Anim->DispatchQueuedAnimEvents();
		TestTrue(TEXT("外部中斷派送後清預約且保持淡出鎖定"), Fighter->bAttackInterrupted && Fighter->CommandBuffer.Attack.IsNone() && Fighter->IsAttacking());
	}
	if (BeginBufferedAttack())
	{
		UAnimInstance* Anim = Fighter->GetMesh()->GetAnimInstance();
		Anim->UpdateAnimation(0.0f, false, UAnimInstance::EUpdateAnimationFlag::ForceParallelUpdate);
		FAnimMontageInstance* Instance = Fighter->GetAttackInstance();
		Instance->SetPosition(Fighter->AttackTiming.DamageBegin + 0.01f);
		FAnimNotifyEventReference Reference;
		Reference.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Instance->GetInstanceID());
		Instance->Stop(Fighter->CurrentAttack.Montage->BlendOut, true);
		Fighter->BeginActiveHitbox(Fighter->CurrentAttack.Montage, Reference);
		TestNull(TEXT("外部中斷結果待派送時不開 Hitbox"), Fighter->GetActiveHitbox());
		Anim->DispatchQueuedAnimEvents();
	}
	if (BeginBufferedAttack())
	{
		UAnimInstance* Anim = Fighter->GetMesh()->GetAnimInstance();
		Anim->UpdateAnimation(0.0f, false, UAnimInstance::EUpdateAnimationFlag::ForceParallelUpdate);
		FAnimMontageInstance* Instance = Fighter->GetAttackInstance();
		Instance->SetPosition(Fighter->AttackTiming.Enable + 0.01f);
		// 自然淡出也會 IsStopped；取得非中斷結果後，Disable 前仍可消耗原預約。
		Instance->Stop(Fighter->CurrentAttack.Montage->BlendOut, false);
		Fighter->UpdateAttack();
		TestEqual(TEXT("自然淡出結果待派送時先暫停消耗"), Fighter->CurrentAttack.Id, 1);
		Anim->DispatchQueuedAnimEvents();
		TestEqual(TEXT("自然淡出確認後同次更新於 Disable 前接 Y"), Fighter->CurrentAttack.Id, 3);
	}
	if (BeginBufferedAttack())
	{
		Fighter->GetHealthComponent()->ResetToMaxHealth();
		Fighter->SubmitCommand(TEXT("Y"), {});
		Fighter->GetHealthComponent()->ApplyDamage(100);
		TestTrue(TEXT("生命值從正值歸零只清預約，窗口仍在"), Fighter->CommandBuffer.Attack.IsNone() && Fighter->IsCommandPreorderOpen());
		Fighter->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		Fighter->UpdateAttack();
		TestTrue(TEXT("離地立即中斷並清理，淡出保留鎖定"), Fighter->bAttackInterrupted && Fighter->CommandBuffer.Attack.IsNone() && Fighter->IsAttacking());
	}
	if (BeginBufferedAttack())
	{
		Fighter->GetMesh()->InitAnim(true);
		AddExpectedError(TEXT("playback owner or instance lost"), EAutomationExpectedErrorFlags::Contains, 1);
		Fighter->UpdateAttack();
		TestTrue(TEXT("播放者重建安全解鎖"), !Fighter->IsAttacking() && Fighter->CommandBuffer.Attack.IsNone());
	}
	if (BeginBufferedAttack())
	{
		Fighter->EndPlay(EEndPlayReason::Destroyed);
		TestTrue(TEXT("EndPlay 清預約及鎖定"), !Fighter->IsAttacking() && Fighter->CommandBuffer.Attack.IsNone());
	}
	if (BeginBufferedAttack())
	{
		Opponent->Destroy();
		Fighter->UpdateAttack();
		TestTrue(TEXT("失去對手清預約並中斷"), Fighter->bAttackInterrupted && Fighter->CommandBuffer.Attack.IsNone());
	}
	{
		// 準備後才讓下一招失去骨架，隔離 SubmitCommand 的播放拒絕；不修改或保存正式動畫資產。
		FTndaCommandRow Next = *Table->FindRow<FTndaCommandRow>(TEXT("3"), TEXT("CPU rejected followup"));
		Next.Keys = TEXT("X");
		Table->AddRow(TEXT("3"), Next);
		AFightingCpuCharacter* Cpu = World->SpawnActor<AFightingCpuCharacter>(CpuClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
		AFightingCharacter* Other = World->SpawnActor<AFightingCharacter>(CpuClass, FVector(0, 90, 0), FRotator::ZeroRotator, SpawnParameters);
		if (!TestNotNull(TEXT("拒絕情境 CPU"), Cpu) || !TestNotNull(TEXT("拒絕情境對手"), Other)) { return false; }
		Cpu->SpawnDefaultController();
		Cpu->SetOpponent(Other);
		Other->SetOpponent(Cpu);
		Cpu->NotifyMatchReady();
		Cpu->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		Cpu->GetMesh()->InitAnim(true);
		if (!TestEqual(TEXT("唯一一般候選自主起 X"), Cpu->TryStartAIAttack(), EFightingCommandResult::Started)) { return false; }
		TestEqual(TEXT("一般 selector 遮住同語意後續列"), Cpu->CurrentAttack.Id, 1);
		Cpu->GetAttackInstance()->SetPosition(Cpu->AttackTiming.Enable + 0.01f);
		UAnimMontage* NextMontage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Attack_02.AM_Attack_02"));
		if (!TestNotNull(TEXT("正式後續 Montage"), NextMontage)) { return false; }
		USkeleton* OriginalSkeleton = NextMontage->GetSkeleton();
		ON_SCOPE_EXIT { NextMontage->SetSkeleton(OriginalSkeleton); };
		NextMontage->SetSkeleton(nullptr);
		AddExpectedError(TEXT("invalid animation configuration"), EAutomationExpectedErrorFlags::Contains, 1);
		Cpu->TrySubmitAIFollowup();
		TestEqual(TEXT("Link 限定仍選中被全表遮住的 ID"), Cpu->AISelectedCommandId, FName(TEXT("3")));
		TestTrue(TEXT("窗口內播放拒絕保留本招並清預約"), Cpu->CurrentAttack.Id == 1 && Cpu->CommandBuffer.Attack.IsNone());
		NextMontage->SetSkeleton(OriginalSkeleton);
		Cpu->TrySubmitAIFollowup();
		TestTrue(TEXT("播放資格恢復仍不重送後續"), Cpu->CurrentAttack.Id == 1 && Cpu->CommandBuffer.Attack.IsNone());
	}
	return true;
}

#endif
