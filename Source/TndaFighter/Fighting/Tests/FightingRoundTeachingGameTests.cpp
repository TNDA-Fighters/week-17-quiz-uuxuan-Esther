// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Fighting/FightingGameMode.h"
#include "Fighting/FightingPlayerController.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Fighting/FightingCpuController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

/**
 * Game World 的有界代表驗收；只經正式 Getter／Console，不建立第二套回合或 PIE 生命週期。
 * 三個暫停點等待外部原生像素擷取；逾時或結束均還原 AI、情境、顯示與暫停。
 */
class FRoundTeachingGameCommand : public IAutomationLatentCommand
{
public:
	/** 測試本體由 Automation 持有至 latent 結束；期限採牆鐘，不受暫停影響。 */
	explicit FRoundTeachingGameCommand(FAutomationTestBase* InTest) : Test(InTest) {}
	/** 即使 Automation 中止命令，仍撤回本案例的操作。 */
	virtual ~FRoundTeachingGameCommand() override { Restore(); }
	/** 每個可用引擎幀檢查公開狀態，不以自行填入結果或 Actor 終態完成案例。 */
	virtual bool Update() override
	{
		if (FPlatformTime::Seconds() - Started > 180.0)
		{
			Test->AddError(TEXT("Development Game teaching acceptance timed out."));
			return true;
		}
		if (!World.IsValid())
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::Game && IsValid(Context.World())) { World = Context.World(); break; }
			}
		}
		UWorld* Current = World.Get();
		AFightingGameMode* Mode = Current ? Current->GetAuthGameMode<AFightingGameMode>() : nullptr;
		AFightingPlayerController* Controller = Current ? Cast<AFightingPlayerController>(UGameplayStatics::GetPlayerController(Current, 0)) : nullptr;
		if (!IsValid(Mode) || !IsValid(Controller) || !Mode->HasValidRoundParticipants()) { return false; }
		FString State;
		const FString Text = Controller->GetRoundTeachingDebugText(State);
		if (Stage == 0)
		{
			if (Mode->GetRoundState() != EFightingRoundState::Ready && Mode->GetRoundState() != EFightingRoundState::Fight) { return false; }
			Test->TestTrue(TEXT("Development configuration"), FApp::GetBuildConfiguration() == EBuildConfiguration::Development);
			Test->TestEqual(TEXT("Default display"), State, FString(TEXT("Visible")));
			Test->TestTrue(TEXT("Fresh result placeholder"), Text.Contains(TEXT("尚無正式結果")));
			const AFightingCharacter* Fighter = Cast<AFightingCharacter>(Controller->GetPawn());
			Cpu = Cast<AFightingCpuController>(Fighter->GetOpponent()->GetController());
			bOriginalAI = Cpu.IsValid() && Cpu->IsAIEnabled();
			bOriginalPaused = Current->IsPaused();
			bConfigured = true;
			GEngine->Exec(Current, TEXT("tnda.Debug.CPUAI off"));
			UGameplayStatics::SetGamePaused(Current, true);
			Publish(TEXT("boot"), Controller);
			Stage = 1;
			return false;
		}
		if (Stage == 1 && Captured(TEXT("boot")))
		{
			GEngine->Exec(Current, TEXT("tnda.Debug.ShowRoundDebug off"));
			Stage = 2;
			return false;
		}
		if (Stage == 2)
		{
			Test->TestEqual(TEXT("Console off"), State, FString(TEXT("Off")));
			Publish(TEXT("off"), Controller);
			Stage = 3;
			return false;
		}
		if (Stage == 3 && Captured(TEXT("off")))
		{
			GEngine->Exec(Current, TEXT("tnda.Debug.ShowRoundDebug on"));
			UGameplayStatics::SetGamePaused(Current, false);
			Stage = 4;
			return false;
		}
		if (Stage == 4 && Mode->IsRoundFight())
		{
			GEngine->Exec(Current, TEXT("tnda.Debug.RoundScenario cpu_ko"));
			Stage = 5;
			return false;
		}
		if (Stage == 5 && Mode->GetRoundResult().bValid && Text.Contains(TEXT("最近已結算 R1")))
		{
			const FFightingRoundResult Result = Mode->GetRoundResult();
			Test->TestTrue(TEXT("Official KO winner and health"), Result.Winner == EFightingRoundWinner::Player
				&& Result.Reason == EFightingRoundReason::KO && Result.PlayerHealth == 100 && Result.CpuHealth == 0);
			Test->TestEqual(TEXT("Console on after result"), State, FString(TEXT("Visible")));
			Test->TestTrue(TEXT("Result summary"), Text.Contains(TEXT("勝方 1P")) && Text.Contains(TEXT("歸零 Depleted")));
			UGameplayStatics::SetGamePaused(Current, true);
			Publish(TEXT("result"), Controller);
			Stage = 6;
			return false;
		}
		return Stage == 6 && Captured(TEXT("result"));
	}

private:
	/** 檔案只作外部擷取握手；每次新程序先刪除舊 marker，不用文字存在冒充像素。 */
	bool Captured(const TCHAR* Phase) const
	{
		FString Value;
		return FFileHelper::LoadFileToString(Value, *(FPaths::ProjectSavedDir() / TEXT("VibeUE/rtd-development-captured.txt")))
			&& Value.TrimStartAndEnd() == Phase;
	}
	/** 留下實際組態、World 型別／路徑、viewport 與提交文字；畫面另由外部取得。 */
	void Publish(const TCHAR* Phase, AFightingPlayerController* Controller) const
	{
		FString State;
		const FString Text = Controller->GetRoundTeachingDebugText(State);
		int32 Width = 0, Height = 0;
		Controller->GetViewportSize(Width, Height);
		const FString Sample = FString::Printf(TEXT("phase=%s\nconfiguration=%s\ntarget=%s\nworld_type=Game\nworld=%s\nviewport=%dx%d\ndisplay=%s\n%s\n"),
			Phase, LexToString(FApp::GetBuildConfiguration()), LexToString(FApp::GetBuildTargetType()), *World->GetPathName(), Width, Height, *State, *Text);
		Test->TestTrue(TEXT("Write capture probe"), FFileHelper::SaveStringToFile(Sample,
			*(FPaths::ProjectDir() / TEXT(".scratch/round-flow-teaching-debug/evidence/04-development-current.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	}
	/** 只還原本案例的 Console／World 操作，不清所有 Engine 訊息或修改資產。 */
	void Restore()
	{
		if (bConfigured && World.IsValid())
		{
			GEngine->Exec(World.Get(), TEXT("tnda.Debug.FrameScenario off"));
			GEngine->Exec(World.Get(), TEXT("tnda.Debug.ShowRoundDebug on"));
			if (Cpu.IsValid()) { Cpu->SetAIEnabled(bOriginalAI); }
			UGameplayStatics::SetGamePaused(World.Get(), bOriginalPaused);
		}
		bConfigured = false;
	}
	/** 不延長正式 World／CPU 壽命；Automation 本體則由引擎管理。 */
	FAutomationTestBase* Test;
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<AFightingCpuController> Cpu;
	/** 外部擷取有界等待及分段進度，與正式 RoundState 分開。 */
	double Started = FPlatformTime::Seconds();
	int32 Stage = 0;
	/** 只有已實際配置的案例才還原；保存原本 AI 意圖及暫停。 */
	bool bConfigured = false;
	bool bOriginalAI = false;
	bool bOriginalPaused = false;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoundTeachingGameAcceptanceTest, "TndaFighter.Fighting.Round.TeachingGame",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** 只排入 Game context 的代表驗收，不改 Editor 全套測試的既有情境與數量。 */
bool FRoundTeachingGameAcceptanceTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FRoundTeachingGameCommand(this));
	return true;
}
#endif
