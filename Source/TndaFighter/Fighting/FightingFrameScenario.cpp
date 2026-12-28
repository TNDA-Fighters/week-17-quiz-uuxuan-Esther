// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FightingCpuCharacter.h"
#include "FightingCpuController.h"
#include "FightingHealthComponent.h"
#include "FightingGameMode.h"
#include "FightingScenario.h"
#include "FightingPlayerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CoreDelegates.h"
#include "TndaFighter.h"

#if !UE_BUILD_SHIPPING
namespace
{
	/** 情境站位的水平距離（cm）：讓 X 起手第一個 Active 幀就接觸對手（Week 11 幀表的量測距離）。 */
	constexpr float ScenarioDistance = 85.0f;

	/** 站位後雙方需持續待機的遊戲秒數，讓自動面向與落地穩定後才起手。 */
	constexpr double ScenarioSettleSeconds = 0.3;

	/** F 在前兩段揮空時的站距（cm）：大於攻擊判定範圍，且低於攝影機 650 cm 的雙方距離上限。 */
	constexpr float ScenarioWhiffDistance = 320.0f;

	/** 正式 Fight 開始操作後的遊戲時間上限（秒）；逾時立即取消並還原設定。 */
	constexpr double ScenarioTimeoutSeconds = 10.0;

	/** 越頂（AM_CrossOver 的 Airborne Arc）的水平距離（cm）；G 用它檢查落點是否仍在擂台內，與資產上的標記值一致。 */
	constexpr float ScenarioCrossOverArcDistance = 200.0f;
	/** G2 的站距（cm）：小於越頂水平距離，越得過對手；G1 的站距（cm）：大於越頂水平距離，越不過。 */
	constexpr float ScenarioCrossOverNearDistance = 100.0f;
	constexpr float ScenarioCrossOverFarDistance = 250.0f;

	/** 展示結果畫面使用固定 Key，重播可覆蓋，PIE 結束可移除。 */
	constexpr uint64 BranchResultMessageKey = 0x544E4441573132ull;

	/** 情境代號與自動送招計畫；A～C 是幀優勢，D～F 是 Week 12 的第三段分支，G1／G2 是越頂接 6X（ADR-0009）。 */
	struct FFrameScenarioPlan
	{
		/** 情境代號，只用於 Log。 */
		TCHAR Name = 0;
		/** G 的變體：1＝遠距越不過（空中 6X 被拒），2＝近距越過（落地接踢）；其他情境為 0。 */
		int32 Variant = 0;
		/** 完整代號字串（A～F、G1、G2），供 Log 與畫面。 */
		FString Label() const { return Variant > 0 ? FString::Printf(TEXT("%c%d"), Name, Variant) : FString::Chr(Name); }
		/** Player 起手的攻擊語意；B 為 Y，其餘情境為 X。 */
		FName Opener;
		/** 起手方向；只有 C 為 {6}（6X），其餘為空。 */
		TArray<int32> OpenerDirections;
		/** A／B：Player 在起手收尾後的第一個可行動幀送 X；C 不追擊。 */
		bool bPlayerFollowup = false;
		/** C：CPU 沿 Link 在接招窗口內追加 X，打完三段。 */
		bool bCpuChains = false;
		/** D～F：Player 沿正式 Link 打到第三段，CPU 不主動攻擊或防禦。 */
		bool bPlayerChains = false;
		/** E／F：在第二段 Preorder 預約相對前方 6X；D 在窗口內直接送一般 X。 */
		bool bForwardBranch = false;
		/** F：預約後受控移位到對手另一側，只驗舊方向快照。 */
		bool bControlledSwap = false;
		/** G1／G2：Player 出越頂，每幀輪詢「已越過」，越過那一幀（G1 到離地段中點仍未越過時）送相對前方 6X，落地看是否接 ID 2。 */
		bool bCrossOverLink = false;
	};

	/** 正式命中流程留下的接觸：用於結果 Log，不以已提交的輸入代替命中。 */
	struct FScenarioContact
	{
		/** 接觸當幀實際播放的招式 ID，與預定送招分開記錄。 */
		int32 CommandId = 0;
		/** 正式命中判定碰到的 Hurtbox 名稱。 */
		FString Hurtbox;
		/** 接觸發生的 World 遊戲時間（秒），換算相對幀數使用。 */
		float WorldTime = 0.0f;
	};

	/**
		 * FrameScenario 與 RoundScenario 的單一執行期狀態：共用保存設定、回合身分、回呼與還原。
	 * 只經正式介面（SubmitCommand、CancelAttack、防禦覆寫、AI 意圖、生命值重設）操作角色，
	 * 不直接寫入戰鬥狀態、幀優勢或命中分類；情境起手不重設回合，重播前仍等雙方自然回到可行動。
	 */
	class FFrameScenarioCommand
	{
	public:
		/** 註冊 Console 指令、OnEndFrame 驅動與 WorldCleanup 還原。 */
		FFrameScenarioCommand()
			: Command(
				TEXT("tnda.Debug.FrameScenario"),
				TEXT("Auto-play a fighting demo. Usage: tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off"),
				FConsoleCommandWithWorldAndArgsDelegate::CreateRaw(this, &FFrameScenarioCommand::Execute)),
			RoundCommand(TEXT("tnda.Debug.RoundScenario"),
				TEXT("Set up real round conditions. Usage: tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|timeover_draw|player_timeover_win|cpu_timeover_win|ko_at_timeout|reset"),
				FConsoleCommandWithWorldAndArgsDelegate::CreateRaw(this, &FFrameScenarioCommand::ExecuteRound))
		{
			WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddRaw(this, &FFrameScenarioCommand::HandleWorldCleanup);
		}

		/** 模組卸載時沿同一 Stop 還原設定並解除全域回呼；不保留 PIE 物件。 */
		~FFrameScenarioCommand()
		{
			Stop(TEXT("module-unload"));
			FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
			FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);
		}

		/** GameMode 不經 Console 分派即可取消；只處理自己持有的 World，包括尚未改設定的等待。 */
		void CancelForWorld(UWorld* World, const TCHAR* Reason)
		{
			if (World != ScenarioWorld.Get()) { return; }
			if (EndFrameHandle.IsValid() || bSaved) { Stop(Reason); }
			if (GEngine) { GEngine->RemoveOnScreenDebugMessage(BranchResultMessageKey); }
		}

	private:
		/** WaitFight 不改戰鬥或教師設定；Done 已釋放送招與還原設定，只保留完成結果畫面。 */
		enum class EPhase : uint8 { WaitFight, WaitIdle, Settle, Exchange, Done };
		/** 共用清理 Log 仍以實際入口辨識；Frame A～G 的原結果格式不變。 */
		const TCHAR* ScenarioKind() const { return bRoundScenario ? TEXT("RoundScenario") : TEXT("FrameScenario"); }
		/** 實際執行代號；Round 的名稱只描述條件，不代表已產生結果。 */
		FString ActiveLabel() const { return bRoundScenario ? RoundScenarioName : Plan.Label(); }

		/** 正式純到期條件；KO 及之後的競合情境不走此分支。 */
		bool IsTimeOverScenario() const
		{
			return bRoundScenario && (RoundScenarioName == TEXT("timeover_draw")
				|| RoundScenarioName == TEXT("player_timeover_win") || RoundScenarioName == TEXT("cpu_timeover_win"));
		}

		/** 戰鬥條件僅在正式 Fight 受理；reset 由 GameMode 驗證四階段、必要對象及重入。 */
		void ExecuteRound(const TArray<FString>& Args, UWorld* World)
		{
			const FString Arg = Args.Num() == 1 ? Args[0].ToLower() : FString();
			if (Arg != TEXT("player_ko") && Arg != TEXT("cpu_ko") && Arg != TEXT("double_ko") && Arg != TEXT("reset")
				&& Arg != TEXT("timeover_draw") && Arg != TEXT("player_timeover_win") && Arg != TEXT("cpu_timeover_win") && Arg != TEXT("ko_at_timeout"))
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|timeover_draw|player_timeover_win|cpu_timeover_win|ko_at_timeout|reset"));
				return;
			}
			AFightingGameMode* Mode = IsValid(World) && World->IsGameWorld() ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
			if (!IsValid(Mode) || !Mode->HasValidRoundParticipants())
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("RoundScenario refused: requires a valid game World, pairing, controllers and camera."));
				return;
			}
			if (Arg == TEXT("reset"))
			{
				const bool bAccepted = Mode->RequestRoundReset();
				UE_LOG(LogTndaFighter, Display, TEXT("RoundScenario reset: %s round=%d"), bAccepted ? TEXT("accepted") : TEXT("refused (pending, failed or invalid)"), Mode->GetRoundNumber());
				return;
			}
			if (!Mode->IsRoundFight())
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("RoundScenario refused: combat setup requires Fight; no request retained."));
				return;
			}
			// 合法取代會先還原舊刺激，不能拿舊情境的一秒倒數拒絕新情境。
			const double AvailableTime = EndFrameHandle.IsValid() && ScenarioWorld.Get() == World
				&& ScenarioRound == Mode->GetRoundNumber() && SavedRoundDeadline >= 0.0
				? SavedRoundDeadline - World->GetTimeSeconds() : Mode->GetRoundTimer().RemainingSeconds;
			if (Arg.Contains(TEXT("timeover")) && AvailableTime < 1.0)
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("RoundScenario refused: time-over setup requires at least one remaining second; no request retained."));
				return;
			}
			Stop(TEXT("replace"));
			GEngine->RemoveOnScreenDebugMessage(BranchResultMessageKey);
			Player = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
			Cpu = Cast<AFightingCpuCharacter>(Player->GetOpponent());
			Controller = Cast<AFightingCpuController>(Cpu->GetController());
			ScenarioWorld = World;
			ScenarioRound = Mode->GetRoundNumber();
			Plan = FFrameScenarioPlan{};
			bRoundScenario = true;
			RoundScenarioName = Arg;
			ResetProgress(World->GetTimeSeconds());
			Phase = EPhase::WaitFight;
			EndFrameHandle = FCoreDelegates::OnEndFrame.AddRaw(this, &FFrameScenarioCommand::HandleEndFrame);
			UE_LOG(LogTndaFighter, Display, TEXT("RoundScenario accepted: scenario=%s round=%d"), *Arg, ScenarioRound);
		}

		/** 解析參數並啟動或關閉情境。 */
		void Execute(const TArray<FString>& Args, UWorld* World)
		{
			const FString Arg = Args.Num() == 1 ? Args[0] : FString();
			if (Arg.Equals(TEXT("off"), ESearchCase::IgnoreCase))
			{
				Stop(TEXT("off"));
				return;
			}
			FFrameScenarioPlan NewPlan;
			if (!ResolvePlan(Arg, NewPlan))
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off"));
				return;
			}
			AFightingPlayerCharacter* NewPlayer = IsValid(World) && World->IsGameWorld()
				? Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0)) : nullptr;
			AFightingCpuCharacter* NewCpu = IsValid(NewPlayer) ? Cast<AFightingCpuCharacter>(NewPlayer->GetOpponent()) : nullptr;
			AFightingCpuController* NewController = IsValid(NewCpu) ? Cast<AFightingCpuController>(NewCpu->GetController()) : nullptr;
			if (!IsValid(NewController) || NewCpu->GetOpponent() != NewPlayer)
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.FrameScenario requires a game World with the paired Player 0 and CPU."));
				return;
			}
			AFightingGameMode* Mode = World->GetAuthGameMode<AFightingGameMode>();
			if (!IsValid(Mode))
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario refused: requires the formal FightingGameMode round flow."));
				return;
			}
			// 每次取代都先還原舊情境，再於真正開戰時保存新值；不能沿用正在被情境覆寫的值。
			Stop(TEXT("replace"));
			GEngine->RemoveOnScreenDebugMessage(BranchResultMessageKey);
			Player = NewPlayer;
			Cpu = NewCpu;
			Controller = NewController;
			ScenarioWorld = World;
			Plan = NewPlan;
			bRoundScenario = false;
			RoundScenarioName.Reset();
			ScenarioRound = Mode->GetRoundNumber();
			ResetProgress(World->GetTimeSeconds());
			Phase = EPhase::WaitFight;
			if (!EndFrameHandle.IsValid())
			{
				EndFrameHandle = FCoreDelegates::OnEndFrame.AddRaw(this, &FFrameScenarioCommand::HandleEndFrame);
			}
			UE_LOG(LogTndaFighter, Display, TEXT("FrameScenario queued: scenario=%s round=%d waiting=Fight"), *Plan.Label(), ScenarioRound);
		}

		/** 只在同一回合正式 Fight 才保存並修改設定；位置不安全時先拒絕，硬直仍等自然結束。 */
		void BeginExecution(UWorld& World, AFightingPlayerCharacter& P, AFightingCpuCharacter& C, AFightingCpuController& CpuController)
		{
			if ((bRoundScenario || Plan.bPlayerChains || Plan.bCrossOverLink) && !CanPlaceBranch(World, P, C, Plan))
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("%s %s refused: no safe ArenaFloor placement for the demo."), ScenarioKind(), *ActiveLabel());
				Stop(TEXT("unsafe"));
				return;
			}
			bSavedAIEnabled = CpuController.IsAIEnabled();
			SavedDefenseOverride = C.GetDefenseOverride();
			bSavedUseFixedFrameRate = GEngine->bUseFixedFrameRate;
			SavedFixedFrameRate = GEngine->FixedFrameRate;
			bSavedCombatDebug = P.bShowCombatDebug;
			bSaved = true;
			CpuController.SetAIEnabled(false);
			// FixedFrameRate 也等待牆鐘，保留既有 60Hz 展示速度；不改 World 時間倍率或暫停。
			GEngine->bUseFixedFrameRate = true;
			GEngine->FixedFrameRate = 60.0f;
			C.SetDefenseOverride(bRoundScenario || Plan.bPlayerChains || Plan.bCrossOverLink ? EFightingCpuDefenseOverride::Disabled : EFightingCpuDefenseOverride::Forced);
			if (bRoundScenario)
			{
				SavedTestMovement = C.GetTestMovementMode();
				C.SetTestMovementMode(EFightingCpuTestMovementMode::Disabled);
				MovementController = Cast<APlayerController>(P.GetController());
				// SetIgnoreMoveInput 使用引擎堆疊；只撤回自己增加的一層，不抹除教師原有控制。
				MovementController->SetIgnoreMoveInput(true);
				bOwnMoveIgnore = true;
				P.DoMove(0.0f, 0.0f);
			}
			GEngine->Exec(&World, TEXT("tnda.Debug.ShowCombatDebug on"));
			for (AFightingCharacter* Fighter : { static_cast<AFightingCharacter*>(&P), static_cast<AFightingCharacter*>(&C) })
			{
				Fighter->CancelAttack();
				if (UFightingHealthComponent* Health = Fighter->GetHealthComponent()) { Health->ResetToMaxHealth(); }
			}
			ResetProgress(World.GetTimeSeconds());
			UE_LOG(LogTndaFighter, Display, TEXT("%s start: scenario=%s round=%d saved_ai=%s saved_defense=%s saved_fixed_frame_rate=%s"),
				ScenarioKind(), *ActiveLabel(), ScenarioRound, bSavedAIEnabled ? TEXT("on") : TEXT("off"),
				AFightingCpuCharacter::GetDefenseOverrideName(SavedDefenseOverride), bSavedUseFixedFrameRate ? TEXT("on") : TEXT("off"));
		}

		/** A～F、G1、G2 對應的送招計畫；其他參數回傳 false。 */
		static bool ResolvePlan(const FString& Arg, FFrameScenarioPlan& OutPlan)
		{
			if (Arg.Len() == 2 && FChar::ToUpper(Arg[0]) == TEXT('G') && (Arg[1] == TEXT('1') || Arg[1] == TEXT('2')))
			{
				OutPlan.Name = TEXT('G');
				OutPlan.Variant = Arg[1] == TEXT('1') ? 1 : 2;
				OutPlan.Opener = TEXT("Y");
				OutPlan.OpenerDirections = { 6 };
				OutPlan.bCrossOverLink = true;
				return true;
			}
			if (Arg.Len() != 1) { return false; }
			OutPlan.Name = FChar::ToUpper(Arg[0]);
			switch (OutPlan.Name)
			{
			case TEXT('A'): OutPlan.Opener = TEXT("X"); OutPlan.bPlayerFollowup = true; return true;
			case TEXT('B'): OutPlan.Opener = TEXT("Y"); OutPlan.bPlayerFollowup = true; return true;
			case TEXT('C'): OutPlan.Opener = TEXT("X"); OutPlan.OpenerDirections = { 6 }; OutPlan.bCpuChains = true; return true;
			case TEXT('D'): OutPlan.Opener = TEXT("X"); OutPlan.bPlayerChains = true; return true;
			case TEXT('E'): OutPlan.Opener = TEXT("X"); OutPlan.bPlayerChains = true; OutPlan.bForwardBranch = true; return true;
			case TEXT('F'): OutPlan.Opener = TEXT("X"); OutPlan.bPlayerChains = true; OutPlan.bForwardBranch = true; OutPlan.bControlledSwap = true; return true;
			default: return false;
			}
		}

		/** 重播時清空送招進度。 */
		void ResetProgress(double Now)
		{
			Phase = EPhase::WaitIdle;
			StartTime = Now;
			SavedRoundDeadline = -1.0;
			ExactHitFrame = 0;
			SettleStart = -1.0;
			bCpuBlocked = false;
			bPlayerFollowupSent = false;
			bCpuFollowupSent = false;
			ChainedCommandIds.Reset();
			BranchCommandIds.Reset();
			BranchMontages.Reset();
			BranchContacts.Reset();
			LastRecordedHitTime = -1.0f;
			SecondHitstunDeadline = -1.0f;
			SwapPositions.Reset();
			bCompletedBranchResult = false;
			bFirstBranchSent = false;
			bThirdBranchSent = false;
			bBufferedSix = false;
			bControlledMoved = false;
			bSecondContact = false;
			bThirdContact = false;
			bLeftStunBetween = false;
			bCrossOverSent = false;
			bCrossOverCrossed = false;
			CrossOverSubmitResult.Reset();
			CrossOverFacingAtKick.Reset();
		}

		/** 情境的站距：F 用揮空站距、G 依變體取越得過／越不過的距離，其餘用 Week 11 的量測站距。 */
		static float PlanDistance(const FFrameScenarioPlan& InPlan)
		{
			if (InPlan.bControlledSwap) { return ScenarioWhiffDistance; }
			if (InPlan.bCrossOverLink) { return InPlan.Variant == 1 ? ScenarioCrossOverFarDistance : ScenarioCrossOverNearDistance; }
			return ScenarioDistance;
		}

		/** 可行動且沒有攻擊或反應 Montage 殘留；站位與結束判定共用。 */
		static bool IsIdle(const AFightingCharacter& Fighter)
		{
			const USkeletalMeshComponent* Mesh = Fighter.GetMesh();
			const UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
			return AFightingCharacter::IsCombatStateActionable(Fighter.GetCombatState()) && !(Anim && Anim->IsAnyMontagePlaying());
		}

		/** 由正式 ArenaFloor 的 Bounds 留安全邊距，避免 F 的受控換邊把角色送出擂台。 */
		static bool IsArenaPositionSafe(UWorld& World, const FVector& Position)
		{
			TArray<AActor*> Floors;
			UGameplayStatics::GetAllActorsWithTag(&World, TEXT("ArenaFloor"), Floors);
			if (Floors.Num() != 1) { return false; }
			FVector Origin, Extent;
			Floors[0]->GetActorBounds(false, Origin, Extent);
			const float SafeRadius = FMath::Min(Extent.X, Extent.Y) - 100.0f;
			return SafeRadius > 0.0f && FVector::Dist2D(Position, Origin) < SafeRadius;
		}

		/** 起手與受控換邊預定位置均須在場內（G 另要求越頂 200 cm 的落點在場內）；拒絕須發生在修改全域設定之前。 */
		static bool CanPlaceBranch(UWorld& World, const AFightingCharacter& P, const AFightingCharacter& C, const FFrameScenarioPlan& InPlan)
		{
			FVector Axis = C.GetActorLocation() - P.GetActorLocation();
			Axis.Z = 0.0f;
			Axis = Axis.IsNearlyZero() ? P.GetActorForwardVector().GetSafeNormal2D() : Axis.GetSafeNormal2D();
			const FVector Mid = (P.GetActorLocation() + C.GetActorLocation()) * 0.5f;
			const float Half = PlanDistance(InPlan) * 0.5f;
			const FVector PlayerAt = Mid - Axis * Half;
			const FVector CpuAt = Mid + Axis * Half;
			return !Axis.IsNearlyZero() && IsArenaPositionSafe(World, PlayerAt) && IsArenaPositionSafe(World, CpuAt)
				&& (!InPlan.bControlledSwap || IsArenaPositionSafe(World, PlayerAt - Axis * ScenarioWhiffDistance))
				&& (!InPlan.bCrossOverLink || IsArenaPositionSafe(World, PlayerAt + Axis * ScenarioCrossOverArcDistance));
		}

		/** 讀取正式命中流程留下的最近接觸時間與 Hurtbox；每次實際接觸僅記錄一次。 */
		void RecordBranchContact(AFightingPlayerCharacter& P)
		{
			float HitTime = -1.0f;
			const UCapsuleComponent* Hurtbox = P.GetLastHitHurtbox(HitTime);
			if (!Hurtbox || HitTime < StartTime || HitTime <= LastRecordedHitTime || !P.IsAttacking()) { return; }
			LastRecordedHitTime = HitTime;
			const int32 Id = P.CurrentAttack.Id;
			BranchContacts.Add({ Id, Hurtbox->GetName(), HitTime });
			if (Id == 4) { bSecondContact = true; }
			if (Id == 2 || Id == 5) { bThirdContact = true; }
		}

		/**
		 * G1／G2 的送招進度：越頂進行中每幀讀正式的 HasCrossedOpponent()；越過那一幀送相對前方 6X（G2 預期 Buffered），
		 * G1 到離地段中點仍未越過就送一次（預期 Rejected）。落地後由正式接招流程決定是否接 ID 2；ID 2 起招那一幀記面向。
		 */
		void HandleCrossOverFrame(AFightingPlayerCharacter& P, AFightingCpuCharacter& C)
		{
			RecordBranchContact(P);
			const int32 Id = P.IsAttacking() ? P.CurrentAttack.Id : 0;
			if (Id != 0 && (BranchCommandIds.IsEmpty() || BranchCommandIds.Last() != Id))
			{
				BranchCommandIds.Add(Id);
				BranchMontages.Add(GetNameSafe(P.CurrentAttack.Montage));
				if (Id == 2 && BranchCommandIds.Num() >= 2 && BranchCommandIds[BranchCommandIds.Num() - 2] == 6)
				{
					// 面向以 ID 2 起招那一幀的 Actor 前方與對手方向的點積判定，不讀角色的目標面向。
					FVector Toward = C.GetActorLocation() - P.GetActorLocation();
					Toward.Z = 0.0f;
					CrossOverFacingAtKick = FVector::DotProduct(P.GetActorForwardVector().GetSafeNormal2D(), Toward.GetSafeNormal());
				}
			}
			if (Id == 6 && !bCrossOverSent)
			{
				const bool bCrossed = P.HasCrossedOpponent();
				bCrossOverCrossed |= bCrossed;
				const FFightingAttackTiming& Timing = P.GetAttackTiming();
				const bool bPastArcMidpoint = Timing.HasAirborne()
					&& FFightingAttackTiming::Reached(P.GetAttackPosition()) >= (Timing.AirborneBegin + Timing.AirborneEnd) * 0.5f;
				if (bCrossed || (Plan.Variant == 1 && bPastArcMidpoint))
				{
					bCrossOverSent = true;
					const EFightingCommandResult Result = P.SubmitCommand(TEXT("X"), TArray<int32>{ 6 });
					CrossOverSubmitResult = UEnum::GetDisplayValueAsText(Result).ToString();
					FName BufferAttack;
					TArray<int32> BufferDirections;
					float Remaining = 0.0f;
					P.GetCommandBufferStatus(BufferAttack, BufferDirections, Remaining);
					bBufferedSix = BufferAttack == TEXT("X") && BufferDirections.Contains(6) && Remaining > 0.0f;
					UE_LOG(LogTndaFighter, Display, TEXT("FrameScenario %s air-input: frame=%.1f crossed=%d submit=%s buffered_six=%d"),
						*Plan.Label(), P.GetAttackPosition() * 60.0f, bCrossed, *CrossOverSubmitResult.GetValue(), bBufferedSix);
				}
				return;
			}
			if (Id == 0 && !BranchCommandIds.IsEmpty() && IsIdle(P) && IsIdle(C))
			{
				const bool bSelectedKick = BranchCommandIds.Num() >= 2 && BranchCommandIds[0] == 6 && BranchCommandIds[1] == 2;
				const bool bFacing = CrossOverFacingAtKick.IsSet() && CrossOverFacingAtKick.GetValue() > 0.0f;
				const bool bContact = BranchContacts.ContainsByPredicate([](const FScenarioContact& Contact) { return Contact.CommandId == 2; });
				UE_LOG(LogTndaFighter, Display,
					TEXT("FrameScenario done: scenario=%s crossed=%d submit=%s selected=%s facing_opponent=%d contact=%d"),
					*Plan.Label(), bCrossOverCrossed, CrossOverSubmitResult.IsSet() ? *CrossOverSubmitResult.GetValue() : TEXT("none"),
					bSelectedKick ? TEXT("2") : TEXT("none"), bFacing, bContact);
				const FString ResultScreen = FString::Printf(TEXT("FrameScenario %s RESULT: crossed %s | air 6X %s | selected ID %s\nfacing opponent %s | contact %s"),
					*Plan.Label(), bCrossOverCrossed ? TEXT("yes") : TEXT("no"),
					CrossOverSubmitResult.IsSet() ? *CrossOverSubmitResult.GetValue() : TEXT("not sent"),
					bSelectedKick ? TEXT("2") : TEXT("none"), bFacing ? TEXT("yes") : TEXT("no"), bContact ? TEXT("yes") : TEXT("no"));
				GEngine->AddOnScreenDebugMessage(BranchResultMessageKey, 3600.0f, bSelectedKick ? FColor::Green : FColor::Yellow, ResultScreen);
				bCompletedBranchResult = true;
				Stop(TEXT("done"));
			}
		}

		/** D／E／F 的獨立送招進度：D 立即接一般 X；E／F 在 Preorder 保存 6，F 再受控換邊。 */
		void HandleBranchFrame(UWorld& World, AFightingPlayerCharacter& P, AFightingCpuCharacter& C)
		{
			RecordBranchContact(P);
			if (bSecondContact && SecondHitstunDeadline < 0.0f)
			{
				SecondHitstunDeadline = World.GetTimeSeconds() + C.GetStunRemainingSeconds();
			}
			if (bSecondContact && !bThirdContact && C.GetCombatState() != ECombatState::Hitstun) { bLeftStunBetween = true; }
			// Timer 到期與第三擊可能在同一 World Tick 先後發生；EndFrame 所見的新 Hitstun 不能抹掉中間的離開狀態。
			if (bThirdContact && BranchContacts.Last().WorldTime >= SecondHitstunDeadline - KINDA_SMALL_NUMBER) { bLeftStunBetween = true; }
			const int32 Id = P.IsAttacking() ? P.CurrentAttack.Id : 0;
			if (Id != 0 && (BranchCommandIds.IsEmpty() || BranchCommandIds.Last() != Id))
			{
				BranchCommandIds.Add(Id);
				BranchMontages.Add(GetNameSafe(P.CurrentAttack.Montage));
			}
			if (Id == 1 && !bFirstBranchSent && P.IsCommandLinkOpen())
			{
				bFirstBranchSent = true;
				if (P.SubmitCommand(TEXT("X"), {}) != EFightingCommandResult::Started)
				{
					UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario %c: first linked X rejected; auto input stopped."), Plan.Name);
					Stop(TEXT("failed"));
				}
				return;
			}
			if (Id == 4 && !bThirdBranchSent)
			{
				const bool bReady = Plan.bForwardBranch ? P.IsCommandPreorderOpen() && !P.IsCommandLinkOpen() : P.IsCommandLinkOpen();
				if (bReady)
				{
					bThirdBranchSent = true;
					const EFightingCommandResult Result = P.SubmitCommand(TEXT("X"), Plan.bForwardBranch ? TArray<int32>{ 6 } : TArray<int32>{});
					const EFightingCommandResult Expected = Plan.bForwardBranch ? EFightingCommandResult::Buffered : EFightingCommandResult::Started;
					if (Result != Expected)
					{
						UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario %c: third-branch submission failed result=%d; auto input stopped."), Plan.Name, static_cast<int32>(Result));
						Stop(TEXT("failed"));
						return;
					}
					if (Plan.bForwardBranch)
					{
						FName BufferAttack;
						TArray<int32> BufferDirections;
						float Remaining = 0.0f;
						P.GetCommandBufferStatus(BufferAttack, BufferDirections, Remaining);
						bBufferedSix = BufferAttack == TEXT("X") && BufferDirections.Contains(6) && Remaining > 0.0f;
						UE_LOG(LogTndaFighter, Display, TEXT("FrameScenario %c preorder: attack=%s snapshot_direction=%s remaining=%.3f"),
							Plan.Name, *BufferAttack.ToString(), bBufferedSix ? TEXT("6") : TEXT("invalid"), Remaining);
					}
				}
				return;
			}
			if (Plan.bControlledSwap && bThirdBranchSent && !bControlledMoved && Id == 4)
			{
				FVector Axis = C.GetActorLocation() - P.GetActorLocation();
				Axis.Z = 0.0f;
				Axis = Axis.GetSafeNormal();
				const FVector Before = C.GetActorLocation();
				const FVector Target = P.GetActorLocation() - Axis * ScenarioWhiffDistance;
				if (Axis.IsNearlyZero() || !IsArenaPositionSafe(World, Target))
				{
					UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario F refused: controlled-swap destination is unsafe."));
					Stop(TEXT("unsafe"));
					return;
				}
				C.SetActorLocationAndRotation(Target, Axis.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
				C.GetCharacterMovement()->StopMovementImmediately();
				bControlledMoved = true;
				SwapPositions = FString::Printf(TEXT("CONTROLLED SWAP (TEST ONLY): P(%.0f,%.0f) -> (%.0f,%.0f), CPU(%.0f,%.0f) -> (%.0f,%.0f)"),
					P.GetActorLocation().X, P.GetActorLocation().Y, P.GetActorLocation().X, P.GetActorLocation().Y,
					Before.X, Before.Y, C.GetActorLocation().X, C.GetActorLocation().Y);
				UE_LOG(LogTndaFighter, Display, TEXT("FrameScenario F controlled-swap: player=%s cpu_before=%s cpu_after=%s snapshot_direction=%s"),
					*P.GetActorLocation().ToString(), *Before.ToString(), *C.GetActorLocation().ToString(), bBufferedSix ? TEXT("6") : TEXT("invalid"));
				GEngine->AddOnScreenDebugMessage(BranchResultMessageKey, 3600.0f, FColor::Yellow,
					SwapPositions + TEXT("\nBuffered direction [6]; waiting for selected command"));
				return;
			}
			if (Id == 0 && !BranchCommandIds.IsEmpty() && IsIdle(P) && IsIdle(C))
			{
				TArray<FString> Ids;
				for (int32 CommandId : BranchCommandIds) { Ids.Add(FString::FromInt(CommandId)); }
				TArray<FString> Contacts;
				for (const FScenarioContact& Contact : BranchContacts)
				{
					Contacts.Add(FString::Printf(TEXT("%d@%.1ff:%s"), Contact.CommandId,
						(Contact.WorldTime - StartTime) * 60.0f, *Contact.Hurtbox));
				}
				const int32 ExpectedThird = Plan.bForwardBranch ? 2 : 5;
				const bool bExpectedSequence = BranchCommandIds == TArray<int32>{ 1, 4, ExpectedThird };
				const bool bTrueCombo = !Plan.bControlledSwap && bExpectedSequence && BranchContacts.Num() == 3
					&& BranchContacts[0].CommandId == 1 && BranchContacts[1].CommandId == 4
					&& BranchContacts[2].CommandId == ExpectedThird && !bLeftStunBetween;
				UE_LOG(LogTndaFighter, Display,
					TEXT("FrameScenario done: scenario=%c ids=%s montages=%s contacts=%s left_hitstun_between=%d true_combo=%d snapshot_direction=%s controlled_swap=%d selected=%d"),
					Plan.Name, *FString::Join(Ids, TEXT(",")), *FString::Join(BranchMontages, TEXT(",")),
					*FString::Join(Contacts, TEXT(",")), bLeftStunBetween, bTrueCombo,
					bBufferedSix ? TEXT("6") : TEXT("none"), bControlledMoved, BranchCommandIds.IsEmpty() ? 0 : BranchCommandIds.Last());
				FString ResultScreen = FString::Printf(TEXT("FrameScenario %c RESULT: IDs %s | Montages %s\nContacts %s | left Hitstun %s | true combo %s\nSnapshot direction %s | selected ID %d"),
					Plan.Name, *FString::Join(Ids, TEXT(",")), *FString::Join(BranchMontages, TEXT(",")),
					Contacts.IsEmpty() ? TEXT("none") : *FString::Join(Contacts, TEXT(",")),
					bLeftStunBetween ? TEXT("yes") : TEXT("no"), bTrueCombo ? TEXT("yes") : TEXT("no"),
					bBufferedSix ? TEXT("[6]") : TEXT("none"), BranchCommandIds.IsEmpty() ? 0 : BranchCommandIds.Last());
				if (!SwapPositions.IsEmpty()) { ResultScreen += TEXT("\n") + SwapPositions; }
				GEngine->AddOnScreenDebugMessage(BranchResultMessageKey, 3600.0f,
					Plan.bControlledSwap ? FColor::Yellow : FColor::Green, ResultScreen);
				bCompletedBranchResult = true;
				Stop(TEXT("done"));
			}
		}

		/** 只在本情境的正式 6X 實際命中幀縮短期限；不預估 Notify，也不提交結果。 */
		void HandleExactHit(AFightingCharacter* Attacker, AFightingCharacter* Target, uint64 Frame)
		{
			if (Phase != EPhase::Exchange || ExactHitFrame != 0 || Attacker != Player.Get() || Target != Cpu.Get()
				|| Attacker->CurrentAttack.Id != 2) { return; }
			UWorld* World = ScenarioWorld.Get();
			AFightingGameMode* Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
			if (!Mode || Mode->GetRoundNumber() != ScenarioRound || !Mode->IsRoundFight()
				|| Mode->GetRoundTimer().RemainingSeconds <= 0.0) { return; }
			if (Mode->SetScenarioRoundTime(ScenarioRound, 0.0, SavedRoundDeadline))
			{
				ExactHitFrame = Frame;
				UE_LOG(LogTndaFighter, Display, TEXT("RoundScenario hit-expiry: round=%d frame=%llu player_hp=%d cpu_hp=%d remaining=%.6f"),
					ScenarioRound, Frame, Attacker->GetHealthComponent()->CurrentHealth, Target->GetHealthComponent()->CurrentHealth, Mode->GetRoundTimer().RemainingSeconds);
			}
		}

		/**
		 * 每個引擎 Frame 結束時推進情境：此時命中結算與硬直 Timer 都已處理完，
		 * 「剛變成可行動」的角色在這一刻送招，等同在可行動的第一幀出招。
		 */
		void HandleEndFrame()
		{
			UWorld* World = ScenarioWorld.Get();
			AFightingPlayerCharacter* P = Player.Get();
			AFightingCpuCharacter* C = Cpu.Get();
			if (Phase == EPhase::Done) { return; }
			AFightingGameMode* Mode = IsValid(World) ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
			AFightingCpuController* CpuController = Controller.Get();
			if (!IsValid(Mode) || !IsValid(P) || !IsValid(C) || !IsValid(CpuController)
				|| P->GetOpponent() != C || C->GetOpponent() != P || C->GetController() != CpuController
				|| Mode->GetRoundNumber() != ScenarioRound)
			{
				Stop(TEXT("invalid-round"));
				return;
			}
			if (!Mode->IsRoundFight())
			{
				if (bRoundScenario && Mode->GetRoundResult().bValid)
				{
					const FFightingRoundResult Result = Mode->GetRoundResult();
					const bool bTimeOver = IsTimeOverScenario();
					const bool bExact = RoundScenarioName == TEXT("ko_at_timeout");
					const bool bDouble = RoundScenarioName == TEXT("double_ko") || RoundScenarioName == TEXT("timeover_draw");
					const EFightingRoundWinner ExpectedWinner = bDouble ? EFightingRoundWinner::None
						: RoundScenarioName == TEXT("cpu_ko") || RoundScenarioName == TEXT("player_timeover_win") || bExact ? EFightingRoundWinner::Player : EFightingRoundWinner::Cpu;
					const bool bExpected = Phase == EPhase::Exchange && Result.Round == ScenarioRound
						&& Result.Winner == ExpectedWinner && Result.bDraw == bDouble
						&& Result.Reason == (bTimeOver ? EFightingRoundReason::TimeOver : bDouble ? EFightingRoundReason::DoubleKO : EFightingRoundReason::KO)
						&& (!bExact || (ExactHitFrame != 0 && ExactHitFrame == GFrameCounter && Result.RemainingSeconds == 0.0
							&& Result.PlayerHealth == ExpectedPlayerHealth && Result.CpuHealth == 0
							&& Result.PlayerCause == EFightingKnockOutCause::None && Result.CpuCause == EFightingKnockOutCause::Depleted))
						&& (!bTimeOver || (Result.PlayerHealth == ExpectedPlayerHealth && Result.CpuHealth == ExpectedCpuHealth && Result.RemainingSeconds == 0.0
							&& Result.PlayerCause == (ExpectedWinner == EFightingRoundWinner::Cpu ? EFightingKnockOutCause::TimeOver : EFightingKnockOutCause::None)
							&& Result.CpuCause == (ExpectedWinner == EFightingRoundWinner::Player ? EFightingKnockOutCause::TimeOver : EFightingKnockOutCause::None)));
					UE_LOG(LogTndaFighter, Display, TEXT("RoundScenario %s: scenario=%s round=%d observed_reason=%s frame=%llu"),
						bExpected ? TEXT("done") : TEXT("failed"), *RoundScenarioName, ScenarioRound,
						*UEnum::GetValueAsString(Result.Reason), GFrameCounter);
					if (bExact && bExpected)
					{
						UE_LOG(LogTndaFighter, Display, TEXT("RoundScenario exact: round=%d hit_frame=%llu expiry_frame=%llu result_frame=%llu player_hp=%d cpu_hp=%d remaining=%.6f"),
							ScenarioRound, ExactHitFrame, ExactHitFrame, GFrameCounter, Result.PlayerHealth, Result.CpuHealth, Result.RemainingSeconds);
					}
					Stop(bExpected ? TEXT("done") : TEXT("failed"));
				}
				else if (Phase != EPhase::WaitFight) { Stop(TEXT("round-inactive")); }
				return;
			}
			if (World->IsPaused()) { return; }
			if (Phase == EPhase::WaitFight)
			{
				BeginExecution(*World, *P, *C, *CpuController);
				return;
			}
			const double Now = World->GetTimeSeconds();
			if (Now - StartTime > ScenarioTimeoutSeconds)
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("%s %s timed out: player=%s cpu=%s; cancelled and restoring settings."),
					ScenarioKind(), *ActiveLabel(), *P->GetFighterSummaryText(), *C->GetFighterSummaryText());
				Stop(TEXT("timeout"));
				return;
			}

			if (Phase == EPhase::WaitIdle)
			{
				if (!IsIdle(*P) || !IsIdle(*C)) { return; }
				if ((bRoundScenario || Plan.bPlayerChains || Plan.bCrossOverLink) && !CanPlaceBranch(*World, *P, *C, Plan))
				{
					UE_LOG(LogTndaFighter, Warning, TEXT("%s %s refused: no safe placement when fighters became idle."), ScenarioKind(), *ActiveLabel());
					Stop(TEXT("unsafe"));
					return;
				}
				Place(*P, *C, PlanDistance(Plan));
				SettleStart = Now;
				Phase = EPhase::Settle;
				return;
			}
			if (Phase == EPhase::Settle)
			{
				if (!IsIdle(*P) || !IsIdle(*C)) { SettleStart = Now; return; }
				if (Now - SettleStart < ScenarioSettleSeconds) { return; }
				if (bRoundScenario)
				{
					if (IsTimeOverScenario())
					{
						const int32 High = FMath::Min(P->GetHealthComponent()->CurrentHealth, C->GetHealthComponent()->CurrentHealth);
						if (High < 2) { Stop(TEXT("insufficient-health")); return; }
						if (!Mode->SetScenarioRoundTime(ScenarioRound, 1.0, SavedRoundDeadline)) { Stop(TEXT("insufficient-time")); return; }
						const int32 Low = FMath::Max(1, High - 20);
						ExpectedPlayerHealth = RoundScenarioName == TEXT("cpu_timeover_win") ? Low : High;
						ExpectedCpuHealth = RoundScenarioName == TEXT("player_timeover_win") ? Low : High;
						P->GetHealthComponent()->ApplyDamage(P->GetHealthComponent()->CurrentHealth - ExpectedPlayerHealth);
						C->GetHealthComponent()->ApplyDamage(C->GetHealthComponent()->CurrentHealth - ExpectedCpuHealth);
						UE_LOG(LogTndaFighter, Display, TEXT("RoundScenario timer: scenario=%s round=%d remaining=1.000000 player_hp=%d cpu_hp=%d world=%.6f"),
							*RoundScenarioName, ScenarioRound, ExpectedPlayerHealth, ExpectedCpuHealth, Now);
						Phase = EPhase::Exchange;
						return;
					}
					const bool bExact = RoundScenarioName == TEXT("ko_at_timeout");
					const bool bPlayerLoses = RoundScenarioName != TEXT("cpu_ko") && !bExact;
					const bool bCpuLoses = RoundScenarioName != TEXT("player_ko");
					// 只設置可被一擊擊倒的條件；終態與唯一結果仍由正式 6X 動畫、Hitbox 及幀末流程取得。
					if (bPlayerLoses) { P->GetHealthComponent()->ApplyDamage(P->GetHealthComponent()->CurrentHealth - 1); }
					if (bCpuLoses) { C->GetHealthComponent()->ApplyDamage(C->GetHealthComponent()->CurrentHealth - 1); }
					if (bExact)
					{
						ExpectedPlayerHealth = P->GetHealthComponent()->CurrentHealth;
						ExactHitHandle = AFightingCharacter::OnDebugHitResolved.AddRaw(this, &FFrameScenarioCommand::HandleExactHit);
					}
					const bool bPlayerStarted = !bCpuLoses || P->SubmitCommand(TEXT("X"), TArray<int32>{ 6 }) == EFightingCommandResult::Started;
					const bool bCpuStarted = !bPlayerLoses || C->SubmitCommand(TEXT("X"), TArray<int32>{ 6 }) == EFightingCommandResult::Started;
					if (!bPlayerStarted || !bCpuStarted)
					{
						UE_LOG(LogTndaFighter, Warning, TEXT("RoundScenario failed: real 6X submission rejected; no result fabricated."));
						Stop(TEXT("failed"));
						return;
					}
					Phase = EPhase::Exchange;
					return;
				}
				if (P->SubmitCommand(Plan.Opener, Plan.OpenerDirections) != EFightingCommandResult::Started)
				{
					UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario %c: player opener %s was not started; auto input stopped."), Plan.Name, *Plan.Opener.ToString());
					Stop(TEXT("failed"));
					return;
				}
				Phase = EPhase::Exchange;
				return;
			}
			if (bRoundScenario)
			{
				if (!IsTimeOverScenario() && IsIdle(*P) && IsIdle(*C))
				{
					UE_LOG(LogTndaFighter, Warning, TEXT("RoundScenario failed: attacks completed without the required KO; no result fabricated."));
					Stop(TEXT("failed"));
				}
				return;
			}
			if (Plan.bPlayerChains)
			{
				HandleBranchFrame(*World, *P, *C);
				return;
			}
			if (Plan.bCrossOverLink)
			{
				HandleCrossOverFrame(*P, *C);
				return;
			}

			// Exchange：CPU 只防第一擊，進入 Blockstun 的同一幀改為永不防禦。
			if (!bCpuBlocked && C->GetCombatState() == ECombatState::Blockstun)
			{
				bCpuBlocked = true;
				C->SetDefenseOverride(EFightingCpuDefenseOverride::Disabled);
			}
			const bool bPlayerActionable = AFightingCharacter::IsCombatStateActionable(P->GetCombatState());
			const bool bCpuActionable = AFightingCharacter::IsCombatStateActionable(C->GetCombatState());
			if (!bCpuBlocked)
			{
				if (bPlayerActionable)
				{
					UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario %c: the opener was not blocked; auto input stopped."), Plan.Name);
					Stop(TEXT("failed"));
				}
				return;
			}
			// CPU 從 Blockstun 直接被打進 Hitstun 表示沒有可行動幀，情境與設計不符；停下並提示，不讓 CPU 事後補打一輪無關攻防。
			if (!bCpuFollowupSent && C->GetCombatState() == ECombatState::Hitstun)
			{
				UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario %c: the CPU was hit before it could act; check the frame data. Auto input stopped."), Plan.Name);
				Stop(TEXT("failed"));
				return;
			}
			// 只在可行動時送 X：攻擊中送出會進接招預約而變成連段，不是新的起手。
			if (Plan.bPlayerFollowup && !bPlayerFollowupSent && bPlayerActionable)
			{
				bPlayerFollowupSent = true;
				P->SubmitCommand(TEXT("X"), {});
			}
			if (!bCpuFollowupSent && bCpuActionable)
			{
				bCpuFollowupSent = true;
				C->SubmitCommand(TEXT("X"), {});
			}
			// 每一段有後續（Link 非空）就在接招窗口內追加一次 X；由資料的 Link 決定下一段，這裡不寫死招式 ID。
			const int32 CpuCommandId = C->IsAttacking() ? C->CurrentAttack.Id : 0;
			if (Plan.bCpuChains && CpuCommandId != 0 && !C->CurrentAttack.Link.IsEmpty() && !ChainedCommandIds.Contains(CpuCommandId) && C->IsCommandLinkOpen())
			{
				ChainedCommandIds.Add(CpuCommandId);
				C->SubmitCommand(TEXT("X"), {});
			}
			const bool bAllSent = bCpuFollowupSent && (!Plan.bPlayerFollowup || bPlayerFollowupSent);
			if (bAllSent && IsIdle(*P) && IsIdle(*C))
			{
				// 本輪沒有定案時印 none，不讓上一輪的數字混進結果行。
				const bool bFresh = P->LastFrameAdvantage.bValid && P->LastFrameAdvantage.WorldTime >= StartTime;
				UE_LOG(LogTndaFighter, Display, TEXT("FrameScenario done: scenario=%c player_advantage=%s"),
					Plan.Name, bFresh ? *FString::Printf(TEXT("%+d"), P->LastFrameAdvantage.Frames) : TEXT("none"));
				Stop(TEXT("done"));
			}
		}

		/** 以雙方目前中點與連線方向為基準，放回固定距離並面對面；不依賴特定關卡座標。 */
		static void Place(AFightingCharacter& P, AFightingCharacter& C, float Distance)
		{
			const FVector PLocation = P.GetActorLocation();
			const FVector CLocation = C.GetActorLocation();
			FVector Axis = (CLocation - PLocation) * FVector(1.0, 1.0, 0.0);
			Axis = Axis.IsNearlyZero() ? P.GetActorForwardVector() : Axis.GetSafeNormal();
			const FVector Mid = (PLocation + CLocation) * 0.5;
			const FVector Half = Axis * (Distance * 0.5f);
			P.SetActorLocationAndRotation(FVector(Mid.X - Half.X, Mid.Y - Half.Y, PLocation.Z), Axis.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			C.SetActorLocationAndRotation(FVector(Mid.X + Half.X, Mid.Y + Half.Y, CLocation.Z), (-Axis).Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			for (AFightingCharacter* Fighter : { &P, &C })
			{
				if (UCharacterMovementComponent* Movement = Fighter->GetCharacterMovement()) { Movement->StopMovementImmediately(); }
			}
		}

		/** 先釋放回呼與未完成送招，再還原 AI、防禦、Debug 及固定幀率；等待 Fight 未改設定，不做多餘還原。 */
		void Stop(const TCHAR* Reason)
		{
			const bool bWasActive = EndFrameHandle.IsValid();
			FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);
			EndFrameHandle.Reset();
			AFightingCharacter::OnDebugHitResolved.Remove(ExactHitHandle);
			ExactHitHandle.Reset();
			Phase = EPhase::Done;
			if (SavedRoundDeadline >= 0.0)
			{
				if (UWorld* World = ScenarioWorld.Get())
				{
					if (AFightingGameMode* Mode = World->GetAuthGameMode<AFightingGameMode>()) { Mode->RestoreScenarioRoundTime(ScenarioRound, SavedRoundDeadline); }
				}
				SavedRoundDeadline = -1.0;
			}
			if (!bSaved)
			{
				if (bWasActive)
				{
					UE_LOG(LogTndaFighter, Display, TEXT("%s %s: cancelled before setup scenario=%s round=%d"), ScenarioKind(), Reason, *ActiveLabel(), ScenarioRound);
				}
				else if (FCString::Strcmp(Reason, TEXT("off")) == 0)
				{
					UE_LOG(LogTndaFighter, Display, TEXT("FrameScenario off: no scenario is active."));
				}
				return;
			}
			// 完成與 off 保留教學結果，其餘取消移除未完成／上一場提示。
			if (!bCompletedBranchResult || (FCString::Strcmp(Reason, TEXT("off")) != 0 && FCString::Strcmp(Reason, TEXT("done")) != 0))
			{
				GEngine->RemoveOnScreenDebugMessage(BranchResultMessageKey);
			}
			for (AFightingCharacter* Fighter : { static_cast<AFightingCharacter*>(Player.Get()), static_cast<AFightingCharacter*>(Cpu.Get()) })
			{
				if (!IsValid(Fighter)) { continue; }
				Fighter->ClearCommandBuffer();
				// 正式結果已封住傷害與接招；釋放情境不能截斷勝方本招，實際 Reset 才清播放。
				const AFightingGameMode* Mode = Fighter->GetWorld()->GetAuthGameMode<AFightingGameMode>();
				if (!Mode || Mode->GetRoundState() != EFightingRoundState::RoundOver) { Fighter->CancelAttack(); }
			}
			if (AFightingPlayerCharacter* SavedPlayer = Player.Get())
			{
				SavedPlayer->bShowCombatDebug = bSavedCombatDebug;
				SavedPlayer->SetCombatTraceDebugEnabled(bSavedCombatDebug);
				if (AFightingCpuCharacter* SavedCpu = Cpu.Get()) { SavedCpu->SetCombatTraceDebugEnabled(bSavedCombatDebug); }
			}
			// 角色可能已隨 PIE 結束銷毀；引擎幀率是全域設定，一律還原。
			if (bOwnMoveIgnore)
			{
				if (APlayerController* SavedController = MovementController.Get()) { SavedController->SetIgnoreMoveInput(false); }
				bOwnMoveIgnore = false;
			}
			if (bRoundScenario)
			{
				if (AFightingCpuCharacter* SavedCpu = Cpu.Get()) { SavedCpu->SetTestMovementMode(SavedTestMovement); }
			}
			if (AFightingCpuController* SavedController = Controller.Get()) { SavedController->SetAIEnabled(bSavedAIEnabled); }
			if (AFightingCpuCharacter* SavedCpu = Cpu.Get()) { SavedCpu->SetDefenseOverride(SavedDefenseOverride); }
			GEngine->bUseFixedFrameRate = bSavedUseFixedFrameRate;
			GEngine->FixedFrameRate = SavedFixedFrameRate;
			bSaved = false;
			UE_LOG(LogTndaFighter, Display, TEXT("%s %s: restored ai=%s defense=%s fixed_frame_rate=%s"),
				ScenarioKind(), Reason, bSavedAIEnabled ? TEXT("on") : TEXT("off"), AFightingCpuCharacter::GetDefenseOverrideName(SavedDefenseOverride),
				bSavedUseFixedFrameRate ? TEXT("on") : TEXT("off"));
		}

		/** PIE 結束時還原固定幀率並清除展示訊息，避免影響 Editor 與後續 Automation。 */
		void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
		{
			if ((bSaved || EndFrameHandle.IsValid()) && World == ScenarioWorld.Get())
			{
				Stop(TEXT("world-cleanup"));
			}
			else if (World == ScenarioWorld.Get()) { GEngine->RemoveOnScreenDebugMessage(BranchResultMessageKey); }
		}

		/** Console 指令註冊物件；隨模組存活。 */
		FAutoConsoleCommandWithWorldAndArgs Command;
		/** Round 的 Console 註冊與 Frame 共用本物件；不另建立回呼、設定快照或執行權。 */
		FAutoConsoleCommandWithWorldAndArgs RoundCommand;
		/** PIE 結束時還原設定的 WorldCleanup 回呼。 */
		FDelegateHandle WorldCleanupHandle;
		/** 情境進行中每個引擎 Frame 結束時推進流程；Stop 時解除。 */
		FDelegateHandle EndFrameHandle;

		/** 情境所在的遊戲 World；弱參照，PIE 結束後自然失效。 */
		TWeakObjectPtr<UWorld> ScenarioWorld;
		/** 啟動時沿 Player 0 配對解析的雙方與 CPU Controller；只用弱參照，不延長角色生命週期。 */
		TWeakObjectPtr<AFightingPlayerCharacter> Player;
		TWeakObjectPtr<AFightingCpuCharacter> Cpu;
		TWeakObjectPtr<AFightingCpuController> Controller;
		/** Round 情境對正式玩家 Controller 增加的一層移動忽略；任何 Stop 路徑均撤回自己的一層。 */
		TWeakObjectPtr<APlayerController> MovementController;
		bool bOwnMoveIgnore = false;
		/** Round 暫停 CPU 測試移動的原設定；恢復在 AI 意圖還原之前，保留控制仲裁。 */
		EFightingCpuTestMovementMode SavedTestMovement = EFightingCpuTestMovementMode::Disabled;

		/** Fight 套用前的設定快照；bSaved 為 true 時任何 Stop 原因都須且只須還原一次。 */
		bool bSaved = false;
		bool bSavedAIEnabled = true;
		/** 情境開啟 Combat Debug 前的教師值，完成或取消即還原。 */
		bool bSavedCombatDebug = false;
		EFightingCpuDefenseOverride SavedDefenseOverride = EFightingCpuDefenseOverride::Auto;
		bool bSavedUseFixedFrameRate = false;
		float SavedFixedFrameRate = 30.0f;

		/** 目前情境的送招計畫。 */
		FFrameScenarioPlan Plan;
		/** 唯一執行權目前屬於 Round 或 Frame；合法新請求先 Stop，再切換此種類。 */
		bool bRoundScenario = false;
		FString RoundScenarioName;
		/** 啟動請求所屬的正式 Round；不同編號不得再次送招或回寫站位。 */
		int32 ScenarioRound = 0;
		/** 情境刺激前的當局絕對期限；純到期及精確命中共用，取消時還原且不補回經過時間。 */
		double SavedRoundDeadline = -1.0;
		/** 精確競合只訂閱本次播放；所有停止路徑均解除，0 表示尚未取得實際命中幀。 */
		FDelegateHandle ExactHitHandle;
		uint64 ExactHitFrame = 0;
		/** 建立條件時的正 HP，完成時核對正式結果，不能由當前滿血或勝方倒推。 */
		int32 ExpectedPlayerHealth = 0;
		int32 ExpectedCpuHealth = 0;
		/** 目前階段；Done 時 HandleEndFrame 不再送招。 */
		EPhase Phase = EPhase::Done;
		/** 本輪開始的 World 遊戲時間；逾時判定與「本輪幀優勢」都以它為界。 */
		double StartTime = 0.0;
		/** 雙方站定後開始連續待機的遊戲時間；有人離開待機就重算。 */
		double SettleStart = -1.0;
		/** CPU 已擋下起手（見過 Blockstun），之後防禦覆寫改為 off。 */
		bool bCpuBlocked = false;
		/** 雙方後續 X 各只送一次。 */
		bool bPlayerFollowupSent = false;
		bool bCpuFollowupSent = false;
		/** 情境 C 已在接招窗口追加過 X 的招式 ID；每段只追加一次。 */
		TArray<int32, TInlineAllocator<2>> ChainedCommandIds;
		/** D～F 實際播放的招式與 Montage；每次交接只記一次，結果不能用預定路徑冒充。 */
		TArray<int32> BranchCommandIds;
		TArray<FString> BranchMontages;
		/** 正式判定留下的接觸與最近已記錄時間；不讀預設 Damage 幀數推算命中。 */
		TArray<FScenarioContact> BranchContacts;
		float LastRecordedHitTime = -1.0f;
		/** 第二次接觸所造成的 Hitstun Timer 截止遊戲時間；第三擊同幀重設硬直也不能掩蓋到期。 */
		float SecondHitstunDeadline = -1.0f;
		/** F 的受控換邊站位摘要，完成後與實際選招一起留在畫面。 */
		FString SwapPositions;
		/** 只有 D／E／F 完成結果可在 off 後保留；未完成提示必須清除。 */
		bool bCompletedBranchResult = false;
		/** D～F 各次送招、6 的預約快照及 F 受控移位進度；重播時一起清空。 */
		bool bFirstBranchSent = false;
		bool bThirdBranchSent = false;
		bool bBufferedSix = false;
		bool bControlledMoved = false;
		/** 第二、三次真實接觸之間只要離開 Hitstun，即使後來再命中也不能宣稱真連段。 */
		bool bSecondContact = false;
		bool bThirdContact = false;
		bool bLeftStunBetween = false;
		/** G1／G2：空中 6X 只送一次；是否曾越過、送招結果與 ID 2 起招那一幀的面向點積，重播時一起清空。 */
		bool bCrossOverSent = false;
		bool bCrossOverCrossed = false;
		TOptional<FString> CrossOverSubmitResult;
		TOptional<float> CrossOverFacingAtKick;
	};

	/** 非 Shipping 的教學入口；全域註冊物件不持有強參照，PIE 結束時自動還原。 */
	FFrameScenarioCommand FrameScenarioCommand;
}
#endif

void FightingScenario::CancelForWorld(UWorld* World, const TCHAR* Reason)
{
#if !UE_BUILD_SHIPPING
	FrameScenarioCommand.CancelForWorld(World, Reason);
#endif
}
