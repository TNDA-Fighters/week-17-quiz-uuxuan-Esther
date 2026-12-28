// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingCpuController.h"
#include "Components/StateTreeAIComponent.h"
#include "FightingCpuCharacter.h"
#include "FightingGameMode.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "TndaFighter.h"
#include "Engine/World.h"

namespace
{
#if !UE_BUILD_SHIPPING
	/** 沿此 Game World 的 Player 0 雙向配對解析 CPU；不掃描場景，以免控制別局或未配對的 CPU。失敗回傳 nullptr。 */
	AFightingCpuCharacter* ResolvePairedCpu(UWorld* World)
	{
		AFightingCharacter* Player = IsValid(World) && World->IsGameWorld()
			? Cast<AFightingCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0)) : nullptr;
		AFightingCpuCharacter* Cpu = IsValid(Player) ? Cast<AFightingCpuCharacter>(Player->GetOpponent()) : nullptr;
		return IsValid(Cpu) && Cpu->GetWorld() == World && Cpu->GetOpponent() == Player ? Cpu : nullptr;
	}

	/** 只沿 Player 0 的正式配對找到 CPU，保存目前 Controller 的意圖；不快取 World 或生成替代角色。 */
	void SetCpuAI(const TArray<FString>& Args, UWorld* World)
	{
		// 1. 要求明確的單一 on/off 意圖，避免錯字或多餘參數被默認成停用。
		const bool bEnable = Args.Num() == 1 && (Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase) || Args[0] == TEXT("1"));
		const bool bDisable = Args.Num() == 1 && (Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase) || Args[0] == TEXT("0"));
		if (!bEnable && !bDisable)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.CPUAI on|1|off|0"));
			return;
		}
		// 2. 沿此 Game World 的 Player 0 雙向配對解析目標 Controller。
		AFightingCpuCharacter* Cpu = ResolvePairedCpu(World);
		AFightingCpuController* Controller = IsValid(Cpu) ? Cast<AFightingCpuController>(Cpu->GetController()) : nullptr;
		if (!IsValid(Controller))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.CPUAI requires a game World and the paired CPU Controller."));
			return;
		}
		// 3. 命令只改保存意圖；是否立即執行仍由就緒條件與測試模式仲裁，因此另列出目前阻擋原因。
		Controller->SetAIEnabled(bEnable);
		UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.CPUAI intent=%s reason=%s"),
			bEnable ? TEXT("on") : TEXT("off"), *Controller->GetAIControlBlockReason().ToString());
	}

	/** 非 Shipping 的教學入口；註冊物件不保存角色參照或跨 PIE 的啟用意圖。 */
	FAutoConsoleCommandWithWorldAndArgs CpuAIConsoleCommand(TEXT("tnda.Debug.CPUAI"),
		TEXT("Set the paired CPU AI intent. Usage: tnda.Debug.CPUAI on|1|off|0"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetCpuAI));

	/** 取代舊 `tnda.Debug.CpuAlwaysDef`（不留別名）：沿 Player 0 配對找到 CPU，透過角色正式介面設定防禦覆寫。 */
	void SetCpuDefense(const TArray<FString>& Args, UWorld* World)
	{
		// 1. on／1 固定防禦、off／0 永不防禦、auto 交還 StateTree；其他寫法一律 Warning，不默認任何檔位。
		TOptional<EFightingCpuDefenseOverride> Override;
		if (Args.Num() == 1)
		{
			if (Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase) || Args[0] == TEXT("1")) { Override = EFightingCpuDefenseOverride::Forced; }
			else if (Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase) || Args[0] == TEXT("0")) { Override = EFightingCpuDefenseOverride::Disabled; }
			else if (Args[0].Equals(TEXT("auto"), ESearchCase::IgnoreCase)) { Override = EFightingCpuDefenseOverride::Auto; }
		}
		if (!Override.IsSet())
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.CPUDefense on|1|off|0|auto"));
			return;
		}
		// 2. 沒有遊戲 World 或合法雙向配對時只記 Warning，不快取待套用命令。
		AFightingCpuCharacter* Cpu = ResolvePairedCpu(World);
		if (!IsValid(Cpu))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.CPUDefense requires a game World and a paired CPU."));
			return;
		}
		// 3. 覆寫由角色持有；命中結算與 Debug 都經 EvaluateDefenseIntent 讀它，指令本身不播放或截斷任何反應。
		Cpu->SetDefenseOverride(Override.GetValue());
		UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.CPUDefense %s: cpu=%s state=%s intent=%s"),
			AFightingCpuCharacter::GetDefenseOverrideName(Override.GetValue()), *Cpu->GetName(),
			*StaticEnum<ECombatState>()->GetNameStringByValue(static_cast<int64>(Cpu->GetCombatState())),
			*AFightingCharacter::GetDefenseSourceName(Cpu->EvaluateDefenseIntent()));
	}

	FAutoConsoleCommandWithWorldAndArgs CpuDefenseConsoleCommand(TEXT("tnda.Debug.CPUDefense"),
		TEXT("Override the paired CPU defense intent. Usage: tnda.Debug.CPUDefense on|1|off|0|auto"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetCpuDefense));
#endif
}

AFightingCpuController::AFightingCpuController()
{
	// Spawn 的 OnPossess 早於配對與定位；只能由正式就緒仲裁啟動。
	bStartAILogicOnPossess = false;
	StateTree = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTree"));
	StateTree->SetStartLogicAutomatically(false);
	// 將同一元件交給 AAIController 的 Brain 生命週期管理，Blueprint 只配置它的 StateTreeRef。
	BrainComponent = StateTree;

	// 控制器的空間位置跟隨唯一 Pawn，不以控制旋轉覆蓋共同面向。
	bAttachToPawn = true;
}

void AFightingCpuController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (AFightingCpuCharacter* Cpu = Cast<AFightingCpuCharacter>(InPawn))
	{
		// 角色先仲裁測試模式，StateTree 才能送輸入，Movement 最後消耗單一來源。
		StateTree->AddTickPrerequisiteActor(Cpu);
		Cpu->GetCharacterMovement()->AddTickPrerequisiteComponent(StateTree);
	}
}

void AFightingCpuController::SetAIEnabled(bool bEnabled)
{
	// 相同意圖直接返回，保留正在執行的 Task、近戰記憶及等待期限；on 並不是「重新開始」。
	if (bAIEnabled == bEnabled) { return; }
	bAIEnabled = bEnabled;
	// 在命令當下仲裁，讓 off 立即撤回控制；若測試模式仍開啟，on 只保存到模式退出後才生效。
	RefreshAIControl();
}

FName AFightingCpuController::GetAIControlBlockReason() const
{
	// 先驗證開場、控制歸屬、雙向配對及同 World，避免將「已有 Pawn」誤認為對戰就緒。
	const AFightingCpuCharacter* Cpu = Cast<AFightingCpuCharacter>(GetPawn());
	const AFightingCharacter* Opponent = IsValid(Cpu) ? Cpu->GetOpponent() : nullptr;
	const bool bReady = IsValid(Cpu) && Cpu->IsMatchReady() && IsValid(Opponent)
		&& Opponent->GetOpponent() == Cpu && Cpu->GetController() == this
		&& Cpu->GetWorld() == GetWorld() && Opponent->GetWorld() == GetWorld();
	// 此優先順序也決定清理政策：NotReady 必須取消攻擊，即使同時手動 off 或處於測試模式。
	if (!bReady) { return TEXT("NotReady"); }
	// 回合暫停保留啟用意圖；ReleaseAIControl 的非取消路徑讓勝方本招自然收尾。
	if (!Cpu->IsRoundFight()) { return TEXT("RoundInactive"); }
	// 雙人對戰由 2P 鍵盤操作；放在 ManualOff 之前，任何 CPUAI 指令都無法在雙人模式重新接管。
	if (Cpu->IsVersusControlled()) { return TEXT("Versus"); }
	if (!bAIEnabled) { return TEXT("ManualOff"); }
	return Cpu->IsTestMovementEnabled() ? FName(TEXT("TestMovement")) : NAME_None;
}

void AFightingCpuController::RefreshAIControl()
{
	// 1. 只仲裁誰有控制權；攻擊鎖、距離及下一個行動留給執行中的 StateTree 判斷。
	AFightingCpuCharacter* Cpu = Cast<AFightingCpuCharacter>(GetPawn());
	const FName BlockReason = GetAIControlBlockReason();
	if (!BlockReason.IsNone())
	{
		const bool bNotReady = BlockReason == TEXT("NotReady");
		// 2. 手動 off／測試覆蓋讓已開始的本招正常播完；失去合法控制則走共同取消。
		// NotReady 即使未曾取得 AI 控制也要清理，因為角色可能經共同入口已有攻擊或預約。
		if (bOwnsAIControl || (IsValid(Cpu) && bNotReady))
		{
			ReleaseAIControl(Cpu, bNotReady);
		}
		if (IsValid(Cpu))
		{
			Cpu->AIStage = BlockReason;
		}
		return;
	}
	// 3. 只有「未持有 → 可持有」且 Controller 已 BeginPlay 才啟動一次。
	// 持續持有時不重新 StartLogic，避免每幀清掉 Evaluator 遲滯或重設等待期限。
	if (!bOwnsAIControl && HasActorBegunPlay())
	{
		bOwnsAIControl = true;
		StateTree->StartLogic();
	}
}

void AFightingCpuController::ReleaseAIControl(AFightingCpuCharacter* Cpu, bool bCancelAttack)
{
	// 1. 先停止樹，讓 Task ExitState 撤回移動與等待顯示，再清角色端的控制資料。
	if (bOwnsAIControl)
	{
		StateTree->StopLogic(TEXT("CPU control released"));
		bOwnsAIControl = false;
	}
	if (IsValid(Cpu))
	{
		// 2. 移動、攻擊組認領與輸入預約各自清理；只清 Buffer 無法阻止恢復後替舊起手再預約。
		Cpu->StopAIApproach();
		Cpu->ReleaseAIAttackGroup();
		Cpu->ClearCommandBuffer(TEXT("CPUControlReleased"));
		Cpu->ClearAIDefenseState(true);
		// 3. 只有控制失效／離開世界才要求取消；普通 off 不進此分支，已 Started 的招式仍自然收尾。
		if (bCancelAttack)
		{
			// UnPossess 後角色不再由角色 Tick 呼叫 Controller 仲裁；清理時就更新觀察，避免殘留 Attack。
			Cpu->AIStage = TEXT("NotReady");
			Cpu->CancelAttack();
		}
	}
}

void AFightingCpuController::OnUnPossess()
{
	// 必須先保留 GetPawn 可用的時機完成清理，並拆掉兩條跨角色／元件的 Tick 前置關係。
	if (AFightingCpuCharacter* Cpu = Cast<AFightingCpuCharacter>(GetPawn()))
	{
		ReleaseAIControl(Cpu, true);
		StateTree->RemoveTickPrerequisiteActor(Cpu);
		Cpu->GetCharacterMovement()->RemoveTickPrerequisiteComponent(StateTree);
	}
	Super::OnUnPossess();
}

void AFightingCpuController::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	// 世界結束也走相同釋放入口；即使角色 EndPlay 或 UnPossess 已先呼叫，仍可安全重複清理。
	ReleaseAIControl(Cast<AFightingCpuCharacter>(GetPawn()), true);
	Super::EndPlay(EndPlayReason);
}
