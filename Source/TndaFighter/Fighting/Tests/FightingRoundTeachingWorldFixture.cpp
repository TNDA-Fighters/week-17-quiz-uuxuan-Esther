// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Tests/AutomationCommon.h"
#include "TndaFighter.h"

namespace
{
	/** 僅 Editor 測試持有的空白 World；不生成角色、不寫入正式回合或展示旗標。 */
	TUniquePtr<FTestWorldWrapper> RoundTeachingWorldFixture;
	/** PIE 結束時的保險清理；正常 off 亦撤回訂閱。 */
	FDelegateHandle RoundTeachingFixtureEndHandle;

	/** 引擎 wrapper 負責 GameInstance／WorldContext 的完整撤回，不觸碰存活的正式 World。 */
	void ClearRoundTeachingWorldFixture(bool bSimulating)
	{
		RoundTeachingWorldFixture.Reset();
		FEditorDelegates::PrePIEEnded.Remove(RoundTeachingFixtureEndHandle);
		RoundTeachingFixtureEndHandle.Reset();
	}

	/** 以實際 Engine WorldContext 驗證計數與恢復；只准活動 PIE 建立一個可還原的 fixture。 */
	void SetRoundTeachingWorldFixture(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() == 1 && Args[0] == TEXT("off"))
		{
			ClearRoundTeachingWorldFixture(false);
			return;
		}
		if (!IsValid(World) || World->WorldType != EWorldType::PIE || Args.Num() != 1
			|| (Args[0] != TEXT("on") && Args[0] != TEXT("preview")) || RoundTeachingWorldFixture)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("RoundDebugWorld requires active PIE: on|preview|off; only one fixture."));
			return;
		}
		RoundTeachingWorldFixture = MakeUnique<FTestWorldWrapper>();
		if (!RoundTeachingWorldFixture->CreateTestWorld(Args[0] == TEXT("preview") ? EWorldType::EditorPreview : EWorldType::Game))
		{
			RoundTeachingWorldFixture.Reset();
			UE_LOG(LogTndaFighter, Error, TEXT("RoundDebugWorld could not create its test World."));
			return;
		}
		RoundTeachingFixtureEndHandle = FEditorDelegates::PrePIEEnded.AddStatic(&ClearRoundTeachingWorldFixture);
		UE_LOG(LogTndaFighter, Display, TEXT("RoundDebugWorld fixture: %s"), *RoundTeachingWorldFixture->GetTestWorld()->GetPathName());
	}

	/** 驗收工具只存在 Editor automation 組態；不成為 Development 遊戲的操作功能。 */
	FAutoConsoleCommandWithWorldAndArgs RoundTeachingFixtureCommand(TEXT("tnda.Test.RoundDebugWorld"),
		TEXT("Editor-only empty World fixture: on|preview|off"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetRoundTeachingWorldFixture));
}
#endif
