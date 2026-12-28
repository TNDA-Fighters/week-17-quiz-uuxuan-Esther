// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingCpuController.h"
#include "Fighting/FightingCpuStateTree.h"
#include "Fighting/FightingGameMode.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Editor.h"
#include "Tests/AutomationEditorCommon.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "StateTree.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingCpuDistanceTest, "TndaFighter.Fighting.CPU.DistanceAndControl",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFightingCpuDefenseRuleTest, "TndaFighter.Fighting.CPU.DefenseRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 元件邊界測試仍必須等正式 Fight；不建立缺少回合管理的旁路 World。 */
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FFightingCpuControlRoundCommand, TFunction<void(bool)>, Run);

bool FFightingCpuControlRoundCommand::Update()
{
	UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
	const AFightingGameMode* Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
	if (IsValid(Mode) && Mode->IsRoundFight()) { Run(true); return true; }
	if (FPlatformTime::Seconds() - StartTime > 20.0) { Run(false); return true; }
	return false;
}

/** 不依賴 World 的參數、序列與機率邊界；完整生命週期由正式 StateTree PIE 驗證。 */
bool FFightingCpuDefenseRuleTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("正式預設參數有效"), FFightingCpuEvaluator::AreParametersValid(100.0f, 120.0f, 400.0f, 0.8f, 120.0f, 0.2f, 0.5f));
	TestTrue(TEXT("防禦距離、反應時間與機率零皆為合法關閉邊界"),
		FFightingCpuEvaluator::AreParametersValid(100.0f, 120.0f, 400.0f, 0.8f, 0.0f, 0.0f, 0.0f));
	TestTrue(TEXT("機率一為合法必防邊界"),
		FFightingCpuEvaluator::AreParametersValid(100.0f, 120.0f, 400.0f, 0.8f, 120.0f, 0.2f, 1.0f));
	TestFalse(TEXT("負防禦距離無效"),
		FFightingCpuEvaluator::AreParametersValid(100.0f, 120.0f, 400.0f, 0.8f, -1.0f, 0.2f, 0.5f));
	TestFalse(TEXT("負反應時間無效"),
		FFightingCpuEvaluator::AreParametersValid(100.0f, 120.0f, 400.0f, 0.8f, 120.0f, -0.01f, 0.5f));
	TestFalse(TEXT("機率大於一無效"),
		FFightingCpuEvaluator::AreParametersValid(100.0f, 120.0f, 400.0f, 0.8f, 120.0f, 0.2f, 1.01f));
	TestFalse(TEXT("防禦參數非有限值無效"),
		FFightingCpuEvaluator::AreParametersValid(100.0f, 120.0f, 400.0f, 0.8f,
			std::numeric_limits<float>::quiet_NaN(), 0.2f, 0.5f));

	TestFalse(TEXT("零序列不是威脅"), AFightingCpuCharacter::IsNewDefenseSequence(0, 0));
	TestTrue(TEXT("第一個非零序列是新威脅"), AFightingCpuCharacter::IsNewDefenseSequence(0, 7));
	TestFalse(TEXT("相同序列不補抽"), AFightingCpuCharacter::IsNewDefenseSequence(7, 7));
	TestTrue(TEXT("下一個非零序列可重新判定"), AFightingCpuCharacter::IsNewDefenseSequence(7, 8));
	uint64 ObservedSequence = 7;
	TestTrue(TEXT("反應收尾期間首次看到的新序列立即消耗"),
		AFightingCpuCharacter::ConsumeNewDefenseSequence(ObservedSequence, 8));
	TestEqual(TEXT("觀察值立即更新，不等待舊反應結束"), ObservedSequence, uint64(8));
	TestFalse(TEXT("同一新序列在反應結束後不得補抽"),
		AFightingCpuCharacter::ConsumeNewDefenseSequence(ObservedSequence, 8));
	TestFalse(TEXT("Chance 0 不會抽中"), AFightingCpuCharacter::EvaluateDefenseRoll(0.0f, 0.0f));
	TestTrue(TEXT("Chance 1 對合法 FRand 結果必定抽中"), AFightingCpuCharacter::EvaluateDefenseRoll(0.999999f, 1.0f));
	TestFalse(TEXT("抽選嚴格使用 Roll < Chance"), AFightingCpuCharacter::EvaluateDefenseRoll(0.5f, 0.5f));

	// 防禦意圖優先度：覆寫 on 為 CpuForced、off 為 None，Auto 才看正式 AI 的 Defending 階段。
	using EOverride = EFightingCpuDefenseOverride;
	using ESource = EFightingDefenseSource;
	TestEqual(TEXT("覆寫 on 無論 AI 階段都是 CpuForced"), AFightingCpuCharacter::ResolveDefenseIntent(EOverride::Forced, false), ESource::CpuForced);
	TestEqual(TEXT("覆寫 on 蓋過正式 Defending"), AFightingCpuCharacter::ResolveDefenseIntent(EOverride::Forced, true), ESource::CpuForced);
	TestEqual(TEXT("覆寫 off 無論 AI 階段都是 None"), AFightingCpuCharacter::ResolveDefenseIntent(EOverride::Disabled, true), ESource::None);
	TestEqual(TEXT("Auto 且正式 Defending 為 CpuAI"), AFightingCpuCharacter::ResolveDefenseIntent(EOverride::Auto, true), ESource::CpuAI);
	TestEqual(TEXT("Auto 且未 Defending 為 None"), AFightingCpuCharacter::ResolveDefenseIntent(EOverride::Auto, false), ESource::None);
	TestFalse(TEXT("覆寫 on 期間不做正式抽選"), AFightingCpuCharacter::CanRollAIDefense(EOverride::Forced, true));
	TestFalse(TEXT("覆寫 off 期間不做正式抽選"), AFightingCpuCharacter::CanRollAIDefense(EOverride::Disabled, true));
	TestTrue(TEXT("Auto 且合格才抽選"), AFightingCpuCharacter::CanRollAIDefense(EOverride::Auto, true));
	TestFalse(TEXT("Auto 但不合格不抽選"), AFightingCpuCharacter::CanRollAIDefense(EOverride::Auto, false));
	return true;
}

/** 使用正式 Blueprint、Controller 與已編譯 StateTree，以固定座標驗證公開距離觀察及控制生命週期。 */
bool FFightingCpuDistanceTest::RunTest(const FString& Parameters)
{
	if (Parameters != TEXT("InPIE"))
	{
		if (!GEditor || GEditor->PlayWorld) { AddError(TEXT("CPU 控制驗證需要已停止 PIE 的 stage1 Editor")); return false; }
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
		ADD_LATENT_AUTOMATION_COMMAND(FFightingCpuControlRoundCommand([this](bool bReady)
		{
			if (bReady) { RunTest(TEXT("InPIE")); }
			else { AddError(TEXT("CPU 控制驗證等待正式 Fight 逾時")); }
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		return true;
	}
	UWorld* World = GEditor->PlayWorld;
	UGameInstance* OriginalGameInstance = World->GetGameInstance();
	TSet<AActor*> OriginalActors;
	for (TActorIterator<AActor> It(World); It; ++It) { OriginalActors.Add(*It); }
	// 只在本次同步元件驗證隔離 Reader；TimeOnly 不推進 Actor，保留原「無候選」等待測試目的。
	World->SetGameInstance(nullptr);
	ON_SCOPE_EXIT
	{
		for (TActorIterator<AActor> It(World); It; ++It) { if (!OriginalActors.Contains(*It)) { It->Destroy(); } }
		World->SetGameInstance(OriginalGameInstance);
	};
	UClass* CpuClass = LoadClass<AFightingCpuCharacter>(nullptr,
		TEXT("/Game/Fighting/Blueprints/BP_FightingCpuCharacter.BP_FightingCpuCharacter_C"));
	if (!TestNotNull(TEXT("正式 CPU Blueprint"), CpuClass)) { return false; }
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AFightingCpuCharacter* Cpu = World->SpawnActor<AFightingCpuCharacter>(CpuClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
	AFightingCpuCharacter* Other = World->SpawnActor<AFightingCpuCharacter>(CpuClass, FVector(0, 110, 0), FRotator::ZeroRotator, SpawnParameters);
	if (!TestNotNull(TEXT("CPU"), Cpu) || !TestNotNull(TEXT("對手"), Other)) { return false; }
	Cpu->SpawnDefaultController();
	AFightingCpuController* Controller = Cast<AFightingCpuController>(Cpu->GetController());
	if (!TestNotNull(TEXT("正式 Controller"), Controller)) { return false; }
	Cpu->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Controller->RefreshAIControl();
	TestFalse(TEXT("Possess 不代表開場就緒"), Controller->StateTree->IsRunning());
	TestTrue(TEXT("未就緒不送移動"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	Cpu->SetOpponent(Other);
	Other->SetOpponent(Cpu);
	Controller->RefreshAIControl();
	TestFalse(TEXT("配對後仍等待定位就緒"), Controller->StateTree->IsRunning());
	Cpu->NotifyMatchReady();
	Controller->RefreshAIControl();
	TestTrue(TEXT("就緒後啟動 StateTree"), Controller->StateTree->IsRunning());
	TestFalse(TEXT("110 cm 全新啟用視為遠"), Cpu->bAIInMeleeRange);

	// 只推進正式元件而不積分位移，保留精確邊界；實際 World 移動另由 PIE 驗收。
	auto ObserveDistance = [&](float Distance)
	{
		Other->SetActorLocation(FVector(0, Distance, 0), false, nullptr, ETeleportType::TeleportPhysics);
		Controller->StateTree->TickComponent(1.0f / 60.0f, LEVELTICK_All, nullptr);
	};
	ObserveDistance(100.0f);
	TestTrue(TEXT("100 cm 含入近戰"), Cpu->bAIInMeleeRange);
	ObserveDistance(120.0f);
	TestTrue(TEXT("120 cm 保持近戰"), Cpu->bAIInMeleeRange);
	ObserveDistance(120.01f);
	TestFalse(TEXT("超過 120 cm 離開"), Cpu->bAIInMeleeRange);
	ObserveDistance(110.0f);
	TestFalse(TEXT("中間區間保留遠距離記憶"), Cpu->bAIInMeleeRange);
	ObserveDistance(100.0f);
	ObserveDistance(110.0f);
	TestTrue(TEXT("中間區間保留近距離記憶"), Cpu->bAIInMeleeRange);
	Controller->SetAIEnabled(false);
	TestFalse(TEXT("停用停止 StateTree"), Controller->StateTree->IsRunning());
	TestTrue(TEXT("停用撤回移動輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	Controller->SetAIEnabled(true);
	TestFalse(TEXT("恢復重新初始化中間區間"), Cpu->bAIInMeleeRange);
	ObserveDistance(100.0f);
	ObserveDistance(110.0f);
	Controller->SetAIEnabled(true);
	TestTrue(TEXT("重複 on 不重設距離記憶"), Cpu->bAIInMeleeRange);
	// 無 GameInstance 的隔離世界沒有候選；正式空表屬於資料錯誤，不能拿來當合法的無候選情境。
	Controller->SetAIEnabled(false);
	Other->SetActorLocation(FVector(0, 90, 0));
	Controller->SetAIEnabled(true);
	ObserveDistance(90.0f);
	TestEqual(TEXT("無候選也進入等待"), Cpu->AIStage, FName(TEXT("Waiting")));
	TestTrue(TEXT("無候選不抽選 ID"), Cpu->AISelectedCommandId.IsNone());
	TestEqual(TEXT("無候選等待初值"), Cpu->AIWaitRemaining, 0.8f);
	World->Tick(LEVELTICK_TimeOnly, 0.4f);
	ObserveDistance(90.0f);
	TestTrue(TEXT("半秒內不重試"), Cpu->AIWaitRemaining > 0.39f && Cpu->AIWaitRemaining < 0.41f);
	World->Tick(LEVELTICK_TimeOnly, 0.41f);
	ObserveDistance(90.0f);
	ObserveDistance(90.0f);
	TestEqual(TEXT("等待結束後新一輪無候選再次等待"), Cpu->AIWaitRemaining, 0.8f);
	// 只覆寫隔離世界的正式 component reference，公開參數仍經資產 binding 流入節點。
	auto SetParameter = [&](FName Name, float Value)
	{
		Controller->SetAIEnabled(false);
		FStateTreeReference Reference;
		Reference.SetStateTree(LoadObject<UStateTree>(nullptr, TEXT("/Game/Fighting/AI/ST_FightingCpu.ST_FightingCpu")));
		const FPropertyBagPropertyDesc* Property = Reference.GetParameters().FindPropertyDescByName(Name);
		if (!TestNotNull(TEXT("公開參數存在"), Property)) { return; }
		Reference.SetPropertyOverridden(Property->ID, true);
		Reference.GetMutableParameters().SetValueFloat(Name, Value);
		Controller->StateTree->SetStateTreeReference(Reference);
		Other->SetActorLocation(FVector(0, 110, 0));
		Controller->SetAIEnabled(true);
		ObserveDistance(110.0f);
	};
	SetParameter(TEXT("ApproachSpeed"), 200.0f);
	TestEqual(TEXT("公開速度綁定影響實際移動"), Cpu->GetCharacterMovement()->MaxWalkSpeed, 200.0f);
	SetParameter(TEXT("EnterDistance"), 115.0f);
	TestTrue(TEXT("更改公開進入距離流入近戰判定"), Cpu->bAIInMeleeRange);
	SetParameter(TEXT("ExitDistance"), 105.0f);
	ObserveDistance(100.0f);
	ObserveDistance(106.0f);
	TestFalse(TEXT("更改公開離開距離流入近戰判定"), Cpu->bAIInMeleeRange);
	SetParameter(TEXT("WaitDuration"), 1.3f);
	ObserveDistance(90.0f);
	ObserveDistance(90.0f);
	TestEqual(TEXT("更改公開等待綁定影響 Task"), Cpu->AIWaitRemaining, 1.3f);
	Cpu->AIDefensePhase = EFightingCpuDefensePhase::Preparing;
	Cpu->AIDefenseSequence = 42;
	Cpu->AIDefenseRoll = 0.25f;
	Cpu->AIDefenseRemaining = 0.15f;
	const FString DefenseDebug = Cpu->GetAIDebugText();
	TestTrue(TEXT("Debug 顯示正式防禦階段"), DefenseDebug.Contains(TEXT("Defense Preparing")));
	TestTrue(TEXT("Debug 顯示最近觀察序列"), DefenseDebug.Contains(TEXT("Observed 0")));
	TestTrue(TEXT("Debug 顯示追蹤序列"), DefenseDebug.Contains(TEXT("Sequence 42")));
	TestTrue(TEXT("Debug 顯示抽選值"), DefenseDebug.Contains(TEXT("Roll 0.250")));
	TestTrue(TEXT("Debug 顯示反應剩餘秒數"), DefenseDebug.Contains(TEXT("Ready 0.150 s")));
	TestTrue(TEXT("Debug 顯示覆寫檔位"), DefenseDebug.Contains(TEXT("Override auto")));
	TestTrue(TEXT("Debug 顯示防禦意圖來源"), DefenseDebug.Contains(TEXT("DefIntent None")));
	// 覆寫 on：可待機的 CPU 立即 Defending、意圖 CpuForced；切回 auto 立即回 Neutral，決策記憶不清。
	Cpu->SetDefenseOverride(EFightingCpuDefenseOverride::Forced);
	TestEqual(TEXT("覆寫 on 使待機 CPU 進入 Defending"), Cpu->GetCombatState(), ECombatState::Defending);
	TestEqual(TEXT("覆寫 on 的意圖為 CpuForced"), Cpu->EvaluateDefenseIntent(), EFightingDefenseSource::CpuForced);
	TestTrue(TEXT("Debug 顯示覆寫 on 與 CpuForced"), Cpu->GetAIDebugText().Contains(TEXT("Override on | DefIntent CpuForced")));
	TestEqual(TEXT("覆寫切換不清正式決策記憶"), Cpu->AIDefensePhase, EFightingCpuDefensePhase::Preparing);
	Cpu->SetDefenseOverride(EFightingCpuDefenseOverride::Auto);
	TestEqual(TEXT("切回 auto 立即回 Neutral"), Cpu->GetCombatState(), ECombatState::Neutral);
	Cpu->ClearAIDefenseState(false);
	const FString DebugBefore = Cpu->GetAIDebugText();
	Controller->SetAIEnabled(true);
	TestEqual(TEXT("重複 on 及讀 Debug 不重設等待"), Cpu->GetAIDebugText(), DebugBefore);
	TestTrue(TEXT("Debug 顯示等待遊戲秒"), DebugBefore.Contains(TEXT("Wait 1.300 s")));
	Controller->SetAIEnabled(false);
	TestTrue(TEXT("Debug 區分手動停用"), Cpu->GetAIDebugText().Contains(TEXT("Reason ManualOff")));
	AddExpectedError(TEXT("CPU AI invalid StateTree parameters"), EAutomationExpectedErrorFlags::Contains, 8);
	SetParameter(TEXT("EnterDistance"), 0.0f);
	TestTrue(TEXT("零距離設定不送輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("EnterDistance"), std::numeric_limits<float>::quiet_NaN());
	TestTrue(TEXT("非有限進入距離不送輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("ExitDistance"), 100.0f);
	TestTrue(TEXT("離開距離不得等於進入距離"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("ExitDistance"), std::numeric_limits<float>::infinity());
	TestTrue(TEXT("非有限離開距離不送輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("ApproachSpeed"), 0.0f);
	TestTrue(TEXT("零速度不送輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("ApproachSpeed"), std::numeric_limits<float>::infinity());
	TestTrue(TEXT("非有限速度不送輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("WaitDuration"), -0.8f);
	TestTrue(TEXT("負等待時間不送輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("WaitDuration"), std::numeric_limits<float>::infinity());
	TestTrue(TEXT("非有限等待不送輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	SetParameter(TEXT("ApproachSpeed"), 400.0f);
	Other->Destroy();
	Controller->RefreshAIControl();
	TestFalse(TEXT("對手失效停止"), Controller->StateTree->IsRunning());
	TestTrue(TEXT("失效撤回輸入"), Cpu->GetPendingMovementInputVector().IsNearlyZero());
	TestNull(TEXT("失效不搜尋替代對手"), Cpu->GetOpponent());
	// 只有外部正式配對恢復才可繼續；AI 本身不生成新對手，也不丟失停用意圖。
	Controller->SetAIEnabled(false);
	Other = World->SpawnActor<AFightingCpuCharacter>(CpuClass, FVector(0, 110, 0), FRotator::ZeroRotator, SpawnParameters);
	if (!TestNotNull(TEXT("外部恢復合法對手"), Other)) { return false; }
	TestTrue(TEXT("失效後可正式重建配對"), Cpu->SetOpponent(Other) && Other->SetOpponent(Cpu));
	Controller->RefreshAIControl();
	TestFalse(TEXT("配對恢復仍遵守 off 意圖"), Controller->StateTree->IsRunning());
	Controller->SetAIEnabled(true);
	TestTrue(TEXT("合法配對及 on 才恢復"), Controller->StateTree->IsRunning());
	TestFalse(TEXT("配對恢復重新初始化 110 cm 為遠"), Cpu->bAIInMeleeRange);
	Controller->UnPossess();
	TestFalse(TEXT("UnPossess 保持停止"), Controller->StateTree->IsRunning());
	TestTrue(TEXT("UnPossess Debug 不殘留前次階段"), Cpu->GetAIDebugText().Contains(TEXT("AI: NotReady")));
	return true;
}

#endif
