// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Fighting/FightingGameMode.h"
#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingCpuController.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Fighting/FightingCameraActor.h"
#include "Fighting/FightingHealthComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Components/SkeletalMeshComponent.h"
#include "DataTable/TndaDamageReader.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/UnrealType.h"
#include <limits>

/** 建立延後落地條件；無效設定案例暫改 CDO，不通知或儲存資產，析構時還原。 */
struct FRoundPreparationFixture
{
	/** Automation 持有測試本體直到 latent 結束，供回呼累積斷言。 */
	FAutomationTestBase* Test = nullptr;
	/** GetTests 列出的案例名稱；決定刺激及預期錯誤，不能改正式回合旗標。 */
	FString Case;
	/** 首次 World Tick 前的設定訂閱；fixture 析構時移除。 */
	FDelegateHandle StartedHandle;
	/** PIE 結束前檢查結果的訂閱；fixture 析構時移除。 */
	FDelegateHandle EndedHandle;
	/** 不延長 PIE 物件存活；回呼每次重新驗證。 */
	TWeakObjectPtr<AFightingGameMode> Mode;
	/** PostPIEStarted 已完成定位後才開始取樣。 */
	bool bConfigured = false;
	/** 記錄實際見到 Preparing，避免僅由結果倒推流程。 */
	bool bObservedPreparing = false;
	/** READY 首次觀察只記期限一次。 */
	bool bObservedReady = false;
	/** 必要物件只破壞一次，等待正式錯誤流程結束 PIE。 */
	bool bInvalidated = false;
	/** PrePIEEnded 檢查完成後才釋放 latent 執行權。 */
	bool bEndedSafely = false;
	/** 冪等案例只由正式入口起招一次。 */
	bool bAttackStarted = false;
	/** 延後落地案例已正式暫停；不重複覆蓋時間快照。 */
	bool bPaused = false;
	/** 暫停斷言完成後只恢復一次，再觀察半速 READY。 */
	bool bResumed = false;
	/** 暫停前的 World 遊戲秒，應在暫停期間保持不變。 */
	double PauseTime = -1.0;
	/** 暫停起點的牆鐘秒；暫停後仍可判定觀察時長。 */
	double PauseWall = -1.0;
	/** 暫停前的流程剩餘遊戲秒。 */
	float PauseRemaining = -1.0f;
	/** 首見 READY 的牆鐘秒，驗證半速約需八秒。 */
	double ReadyWall = -1.0;
	/** 正式唯讀剩餘秒數換算的 World 期限。 */
	double ReadyDeadline = -1.0;
	/** 冪等案例起招前等待雙方恢復地面狀態的 World 期限。 */
	double ExerciseAfter = -1.0;
	/** 首次結果期限快照，重複提交不能重新計時。 */
	double ResultDeadline = -1.0;
	/** 整體牆鐘逾時上限的起點，防止錯誤流程懸掛。 */
	double StartedWall = FPlatformTime::Seconds();
	/** 只保存外部播放事件及身分，跨 Reset 後重新送達；不寫角色內部旗標。 */
	FOnMontageEnded StaleEnded;
	FAnimNotifyEventReference StaleNotify;
	TWeakObjectPtr<UAnimMontage> StaleMontage;
	/** 前一回合與序列供正式入口拒絕測試；Stage 0～2 分別為首次出招、等待再戰、新招觀察。 */
	int32 StaleRound = 0;
	uint64 StaleSequence = 0;
	int32 StaleStage = 0;
	/** 起招時從正式 Damage Reader 取得預期扣血量，不用招式名稱猜傷害。 */
	int32 ExpectedDamage = 0;
	/** 自主防禦跨 Reset 的兩次首招，觀察公開序列而不改防禦階段。 */
	int32 DefenseStage = 0;
	int64 PreviousDefenseSequence = 0;
	/** 只暫改反射設定值，不送 Editor 編輯通知或保存資產；所有退出路徑由析構還原。 */
	TWeakObjectPtr<UObject> DurationDefaults;
	double SavedDuration = 0.0;

	/** latent 與弱回呼均不再使用時移除 Editor 訂閱；不保留 PIE UObject。 */
	~FRoundPreparationFixture()
	{
		if (UObject* Defaults = DurationDefaults.Get())
		{
			FindFProperty<FDoubleProperty>(Defaults->GetClass(), TEXT("RoundDurationSeconds"))->SetPropertyValue_InContainer(Defaults, SavedDuration);
		}
		FEditorDelegates::PostPIEStarted.Remove(StartedHandle);
		FEditorDelegates::PrePIEEnded.Remove(EndedHandle);
	}
};

/** 每個 Editor 幀檢查正式狀態；錯誤或完成皆請求正常停止 PIE，不阻塞遊戲執行緒。 */
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FVerifyRoundPreparation, TSharedPtr<FRoundPreparationFixture>, Fixture);

bool FVerifyRoundPreparation::Update()
{
	FAutomationTestBase& Test = *Fixture->Test;
	AFightingGameMode* Mode = Fixture->Mode.Get();
	if (Fixture->bEndedSafely)
	{
		Test.TestTrue(TEXT("曾觀察正式 Preparing"), Fixture->bObservedPreparing);
		return true;
	}
	if (FPlatformTime::Seconds() - Fixture->StartedWall > 20.0)
	{
		Test.AddError(TEXT("回合準備驗證逾時"));
		GEditor->RequestEndPlayMap();
		return true;
	}
	if (!Fixture->bConfigured || !IsValid(Mode)) { return false; }
	const double Now = Mode->GetWorld()->GetTimeSeconds();
	if (Fixture->Case == TEXT("delayed-landing") && Now > 0.1 && !Fixture->bPaused)
	{
		Fixture->bPaused = true;
		Fixture->PauseTime = Now;
		Fixture->PauseWall = FPlatformTime::Seconds();
		Fixture->PauseRemaining = Mode->GetRoundWaitRemainingSeconds();
		Test.TestTrue(TEXT("Preparing 可正式暫停"), Mode->GetWorld()->GetFirstPlayerController()->SetPause(true));
		return false;
	}
	if (Fixture->bPaused && !Fixture->bResumed)
	{
		if (FPlatformTime::Seconds() - Fixture->PauseWall < 0.4) { return false; }
		Test.TestEqual(TEXT("Preparing 暫停不耗遊戲時間"), Now, Fixture->PauseTime);
		Test.TestEqual(TEXT("Preparing 暫停不耗等待"), Mode->GetRoundWaitRemainingSeconds(), Fixture->PauseRemaining);
		Mode->GetWorld()->GetFirstPlayerController()->SetPause(false);
		Mode->GetWorld()->GetWorldSettings()->SetTimeDilation(0.5f);
		Fixture->bResumed = true;
		return false;
	}
	if (Mode->GetRoundState() == EFightingRoundState::Preparing)
	{
		Fixture->bObservedPreparing = true;
		Test.TestFalse(TEXT("Preparing 無開戰資格"), Mode->IsRoundFight());
		for (TActorIterator<AFightingCharacter> It(Mode->GetWorld()); It; ++It)
		{
			Test.TestEqual(TEXT("Preparing 手動送招拒絕"), It->SubmitCommand(TEXT("X"), {}), EFightingCommandResult::Rejected);
		}
	}
	if (Mode->GetRoundState() == EFightingRoundState::Ready && !Fixture->bObservedReady)
	{
		Fixture->bObservedReady = true;
		Fixture->ReadyDeadline = Now + Mode->GetRoundWaitRemainingSeconds();
		Fixture->ReadyWall = FPlatformTime::Seconds();
		Test.TestTrue(TEXT("延後落地未立即 READY"), Now > 0.5);
	}
	if (Fixture->Case == TEXT("reset-cpu-defense"))
	{
		AFightingCpuCharacter* Cpu = nullptr;
		for (TActorIterator<AFightingCpuCharacter> It(Mode->GetWorld()); It; ++It) { Cpu = *It; break; }
		AFightingCharacter* Player = Cpu ? Cpu->GetOpponent() : nullptr;
		if (!IsValid(Player) || !Mode->IsRoundFight()) { return false; }
		if (Fixture->DefenseStage == 0 || Fixture->DefenseStage == 2)
		{
			// 開場距離仍在接近狀態時啟動 AI；新攻擊隨後才建立，不能被 StartLogic 當成已看過。
			CastChecked<AFightingCpuController>(Cpu->GetController())->SetAIEnabled(true);
			Cpu->SetAIRandomSeed(0);
			Player->SetActorLocation(FVector(1800, 1663, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
			Cpu->SetActorLocation(FVector(1800, 1748, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
			Test.TestEqual(TEXT("正式首招供 CPU 觀察"), Player->SubmitCommand(TEXT("X"), {6}), EFightingCommandResult::Started);
			++Fixture->DefenseStage;
			return false;
		}
		if (Cpu->AIDefenseSequence > 0)
		{
			if (Fixture->DefenseStage == 1)
			{
				Fixture->PreviousDefenseSequence = Cpu->AIDefenseSequence;
				Test.TestTrue(TEXT("防禦準備中正式 Reset"), Mode->RequestRoundReset());
				Fixture->DefenseStage = 2;
			}
			else
			{
				Test.TestTrue(TEXT("新回合首招重新觀察"), Cpu->AIDefenseSequence > Fixture->PreviousDefenseSequence);
				Test.TestTrue(TEXT("防禦準備重設仍保留 AI 意圖"), CastChecked<AFightingCpuController>(Cpu->GetController())->IsAIEnabled());
				Test.TestFalse(TEXT("手動中止沒有假結果"), Mode->GetRoundResult().bValid);
				GEditor->RequestEndPlayMap();
			}
		}
		return false;
	}
	if (Fixture->Case == TEXT("reset-stale"))
	{
		AFightingCpuCharacter* Cpu = nullptr;
		for (TActorIterator<AFightingCpuCharacter> It(Mode->GetWorld()); It; ++It) { Cpu = *It; break; }
		AFightingCharacter* Player = Cpu ? Cpu->GetOpponent() : nullptr;
		if (!IsValid(Player) || !Mode->IsRoundFight()) { return false; }
		if (Fixture->StaleStage == 0)
		{
			Test.TestEqual(TEXT("舊回合正式起招"), Player->SubmitCommand(TEXT("X"), {6}), EFightingCommandResult::Started);
			UAnimMontage* Montage = Player->CurrentAttack.Montage;
			FAnimMontageInstance* Instance = Player->GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(Montage);
			if (!Instance) { Test.AddError(TEXT("舊回合缺少原始播放 instance")); return true; }
			Fixture->StaleEnded = Instance->OnMontageEnded;
			Fixture->StaleMontage = Montage;
			Fixture->StaleNotify.AddContextData<UE::Anim::FAnimNotifyMontageInstanceContext>(Instance->GetInstanceID());
			Fixture->StaleSequence = Player->GetAttackSequenceSerial();
			Fixture->StaleRound = Mode->GetRoundNumber();
			Test.TestTrue(TEXT("正式重設受理"), Mode->RequestRoundReset());
			Test.TestFalse(TEXT("同批重設拒絕"), Mode->RequestRoundReset());
			Fixture->StaleStage = 1;
			return false;
		}
		if (Fixture->StaleStage == 1 && Mode->GetRoundNumber() == Fixture->StaleRound + 1)
		{
			Player->SetActorLocation(FVector(1800, 1663, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
			Cpu->SetActorLocation(FVector(1800, 1748, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
			Test.TestFalse(TEXT("舊回合提交拒絕"), Mode->SubmitResolvedRound(Fixture->StaleRound, Player));
			Test.TestEqual(TEXT("新回合正式起招"), Player->SubmitCommand(TEXT("X"), {6}), EFightingCommandResult::Started);
			FTndaDamage Damage;
			Test.TestTrue(TEXT("新回合傷害資料有效"), UTndaDamageReader::TryGetDamage(Mode->GetWorld()->GetGameInstance(), Player->CurrentAttack.DamageId, Damage));
			Fixture->ExpectedDamage = Damage.Damage;
			Test.TestTrue(TEXT("新回合不重用舊序列"), Player->GetAttackSequenceSerial() > Fixture->StaleSequence);
			Fixture->StaleEnded.ExecuteIfBound(Fixture->StaleMontage.Get(), true);
			Player->BeginActiveHitbox(Fixture->StaleMontage.Get(), Fixture->StaleNotify);
			Player->HandleCommandLinkNotify(Fixture->StaleMontage.Get(), Fixture->StaleNotify);
			Player->EndActiveHitbox(Fixture->StaleMontage.Get(), Fixture->StaleNotify);
			Test.TestTrue(TEXT("舊播放回呼不解除新攻擊"), Player->IsAttacking());
			Test.TestNull(TEXT("舊 Notify 不開啟 Startup Hitbox"), Player->GetActiveHitbox());
			Test.TestEqual(TEXT("舊事件不傷害新回合"), Cpu->GetHealthComponent()->CurrentHealth, Cpu->GetHealthComponent()->MaxHealth);
			Fixture->ExerciseAfter = Now + 0.4;
			Fixture->StaleStage = 2;
			return false;
		}
		if (Fixture->StaleStage == 2 && Now >= Fixture->ExerciseAfter)
		{
			Test.TestEqual(TEXT("新回合正式 Active 仍可命中一次"), Cpu->GetHealthComponent()->CurrentHealth, Cpu->GetHealthComponent()->MaxHealth - Fixture->ExpectedDamage);
			Test.TestTrue(TEXT("舊結束事件未提早解鎖"), Player->IsAttacking());
			Test.TestFalse(TEXT("重設不偽造結果"), Mode->GetRoundResult().bValid);
			GEditor->RequestEndPlayMap();
		}
		return false;
	}
	if (Fixture->Case == TEXT("result-idempotence"))
	{
		AFightingCpuCharacter* Cpu = nullptr;
		for (TActorIterator<AFightingCpuCharacter> It(Mode->GetWorld()); It; ++It) { Cpu = *It; break; }
		AFightingCharacter* Player = Cpu ? Cpu->GetOpponent() : nullptr;
		if (!IsValid(Player)) { return false; }
		if (Mode->GetRoundState() == EFightingRoundState::RoundOver)
		{
			if (Fixture->ResultDeadline < 0) { Fixture->ResultDeadline = Now + Mode->GetRoundWaitRemainingSeconds(); }
			const float Remaining = Mode->GetRoundWaitRemainingSeconds();
			Test.TestFalse(TEXT("重複正式提交拒絕"), Mode->SubmitResolvedRound(Mode->GetRoundNumber(), Player));
			Test.TestFalse(TEXT("過期正式提交拒絕"), Mode->SubmitResolvedRound(Mode->GetRoundNumber() - 1, Cpu));
			Test.TestEqual(TEXT("拒絕提交不刷新等待"), Mode->GetRoundWaitRemainingSeconds(), Remaining);
			FFightingRoundResult Copy = Mode->GetRoundResult();
			Copy.Winner = EFightingRoundWinner::Cpu;
			Copy.CpuHealth = 100;
			Test.TestEqual(TEXT("修改副本不改寫勝方"), Mode->GetRoundResult().Winner, EFightingRoundWinner::Player);
			Test.TestEqual(TEXT("修改副本不改寫 HP"), Mode->GetRoundResult().CpuHealth, 0);
			Test.TestTrue(TEXT("跨幀期限未重啟"), FMath::Abs(Now + Remaining - Fixture->ResultDeadline) < 0.001);
			if (Remaining < 1.0) { GEditor->RequestEndPlayMap(); }
			return false;
		}
		if (!Mode->IsRoundFight()) { return false; }
		if (!Fixture->bInvalidated)
		{
			Fixture->bInvalidated = true;
			Player->SetActorLocation(FVector(1800, 1663, 302.1));
			Cpu->SetActorLocation(FVector(1800, 1748, 302.1));
			Player->GetCharacterMovement()->StopMovementImmediately();
			Cpu->GetCharacterMovement()->StopMovementImmediately();
			Fixture->ExerciseAfter = Now + 0.1;
			return false;
		}
		if (!Fixture->bAttackStarted && Now >= Fixture->ExerciseAfter)
		{
			Fixture->bAttackStarted = true;
			Test.TestFalse(TEXT("Fight 過期編號不能提交"), Mode->SubmitResolvedRound(0, Player));
			Cpu->GetHealthComponent()->ApplyDamage(Cpu->GetHealthComponent()->CurrentHealth - 15);
			Test.TestEqual(TEXT("正式 6X 起手"), Player->SubmitCommand(TEXT("X"), {6}), EFightingCommandResult::Started);
		}
		return false;
	}
	if (Mode->GetRoundState() != EFightingRoundState::Fight) { return false; }
	if (Fixture->Case.StartsWith(TEXT("duration-")))
	{
		Test.AddError(TEXT("無效回合秒數竟允許開戰"));
		GEditor->RequestEndPlayMap();
		return false;
	}
	if (Fixture->Case == TEXT("delayed-landing"))
	{
		Test.TestTrue(TEXT("Preparing、READY 皆實際觀察"), Fixture->bObservedPreparing && Fixture->bObservedReady);
		Test.TestTrue(TEXT("ROUND／READY 完整四遊戲秒"), Now >= Fixture->ReadyDeadline && Now - Fixture->ReadyDeadline < 0.1);
		const double WallElapsed = FPlatformTime::Seconds() - Fixture->ReadyWall;
		Test.TestTrue(TEXT("半速開場約八牆鐘秒"), WallElapsed >= 7.6 && WallElapsed <= 8.6);
		Test.TestFalse(TEXT("沒有假結果"), Mode->GetRoundResult().bValid);
		GEditor->RequestEndPlayMap();
		return false;
	}
	if (!Fixture->bInvalidated)
	{
		Fixture->bInvalidated = true;
		if (Fixture->Case == TEXT("invalid-controller"))
		{
			for (TActorIterator<AFightingCpuCharacter> It(Mode->GetWorld()); It; ++It) { It->GetController()->UnPossess(); }
		}
		else if (Fixture->Case == TEXT("invalid-camera"))
		{
			for (TActorIterator<AFightingCameraActor> It(Mode->GetWorld()); It; ++It) { It->Destroy(); }
		}
		Test.TestFalse(TEXT("必要對象失效時拒絕正式 Reset，不略過初始化防呆"), Mode->RequestRoundReset());
	}
	return false;
}

/** 在 stage1 的真正 PIE World 執行回合前置條件，使用弱訂閱避免跨場殘留。 */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FFightingRoundPreparationTest,
	"TndaFighter.Fighting.Round.Preparation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 每個案例獨立啟停 PIE，避免失效刺激污染下一案例。 */
void FFightingRoundPreparationTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const TCHAR* Name : {TEXT("delayed-landing"), TEXT("timeout"), TEXT("invalid-controller"), TEXT("invalid-camera"), TEXT("result-idempotence"), TEXT("reset-stale"), TEXT("reset-cpu-defense"),
		TEXT("duration-zero"), TEXT("duration-negative"), TEXT("duration-nan"), TEXT("duration-infinity")})
	{
		Names.Add(Name);
		Commands.Add(Name);
	}
}

/** 必須在已停止 PIE 的 stage1 Editor；先註冊前後回呼再啟動，不變更儲存資產。 */
bool FFightingRoundPreparationTest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld) { AddError(TEXT("需要 stage1 Editor，且 PIE 必須停止")); return false; }
	if (Parameters != TEXT("delayed-landing") && Parameters != TEXT("result-idempotence") && !Parameters.StartsWith(TEXT("reset-")))
	{
		AddExpectedError(Parameters.StartsWith(TEXT("duration-")) ? TEXT("Round Duration Seconds 必須") : Parameters == TEXT("timeout") ? TEXT("Preparing 超過 5") : TEXT("回合必要對象失效"),
			EAutomationExpectedErrorFlags::Contains, 1);
	}
	auto Fixture = MakeShared<FRoundPreparationFixture>();
	Fixture->Test = this;
	Fixture->Case = Parameters;
	const TWeakPtr<FRoundPreparationFixture> WeakFixture = Fixture;
	Fixture->StartedHandle = FEditorDelegates::PostPIEStarted.AddLambda([WeakFixture](bool)
	{
		const auto Fixture = WeakFixture.Pin();
		if (!Fixture) { return; }
		UWorld* World = GEditor->PlayWorld;
		Fixture->Mode = World ? World->GetAuthGameMode<AFightingGameMode>() : nullptr;
		if (!Fixture->Mode.IsValid()) { return; }
		if (Fixture->Case.StartsWith(TEXT("duration-")))
		{
			UObject* Defaults = Fixture->Mode->GetClass()->GetDefaultObject();
			FDoubleProperty* Property = FindFProperty<FDoubleProperty>(Defaults->GetClass(), TEXT("RoundDurationSeconds"));
			Fixture->DurationDefaults = Defaults;
			Fixture->SavedDuration = Property->GetPropertyValue_InContainer(Defaults);
			const double Invalid = Fixture->Case == TEXT("duration-zero") ? 0.0 : Fixture->Case == TEXT("duration-negative") ? -1.0
				: Fixture->Case == TEXT("duration-nan") ? std::numeric_limits<double>::quiet_NaN() : std::numeric_limits<double>::infinity();
			Property->SetPropertyValue_InContainer(Defaults, Invalid);
		}
		for (TActorIterator<AFightingCharacter> It(World); It; ++It)
		{
			It->SetActorLocation(It->GetActorLocation() + FVector(0, 0, Fixture->Case == TEXT("timeout") ? 30000 : 700));
			It->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		}
		for (TActorIterator<AFightingCpuController> It(World); It; ++It) { It->SetAIEnabled(false); }
		Fixture->bConfigured = true;
	});
	Fixture->EndedHandle = FEditorDelegates::PrePIEEnded.AddLambda([WeakFixture](bool)
	{
		const auto Fixture = WeakFixture.Pin();
		if (!Fixture) { return; }
		if (AFightingGameMode* Mode = Fixture->Mode.Get())
		{
			Fixture->Test->TestEqual(TEXT("只有正式命中案例有結果"), Mode->GetRoundResult().bValid, Fixture->Case == TEXT("result-idempotence"));
			if (Fixture->Case != TEXT("delayed-landing") && Fixture->Case != TEXT("result-idempotence") && !Fixture->Case.StartsWith(TEXT("reset-")))
			{
				Fixture->Test->TestFalse(TEXT("設定失效後資格關閉"), Mode->IsRoundFight());
				Fixture->Test->TestEqual(TEXT("錯誤後清除等待"), Mode->GetRoundWaitRemainingSeconds(), -1.0f);
				Fixture->Test->TestFalse(TEXT("設定錯誤沒有有效倒數"), Mode->GetRoundTimer().bValid);
				if (Fixture->Case == TEXT("timeout"))
				{
					Fixture->Test->TestTrue(TEXT("準備逾時以五遊戲秒計"), Mode->GetWorld()->GetTimeSeconds() >= 5.0);
				}
			}
			Fixture->bEndedSafely = true;
		}
	});
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FVerifyRoundPreparation(Fixture));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
