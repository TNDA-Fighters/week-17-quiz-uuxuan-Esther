// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !WITH_EDITOR

#include "DataTable/TndaCommandReader.h"
#include "DataTable/TndaDamageReader.h"
#include "Animation/AnimMontage.h"
#include "Fighting/FightingHealthComponent.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingCpuController.h"
#include "Engine/Engine.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"

/** 舊手動攻擊 fixture 停用自主 AI 後，等原攻擊與落地完整結束再執行斷言；不放寬正式攻擊鎖。
 * 弱參照避免跨世界留住角色；5 秒 wall-clock 僅作逾時防護，沒有推進或取消攻擊。 */
DEFINE_LATENT_AUTOMATION_COMMAND_FOUR_PARAMETER(FTndaWaitForRuntimeSmokeReady, FAutomationTestBase*, Test, TWeakObjectPtr<AFightingCpuCharacter>, Cpu, double, StartTime, TFunction<void()>, Continue);
bool FTndaWaitForRuntimeSmokeReady::Update()
{
	AFightingCpuCharacter* Target = Cpu.Get();
	AFightingCharacter* Player = Target ? Target->GetOpponent() : nullptr;
	if (!Target || !Player)
	{
		Test->AddError(TEXT("靜止靶 fixture 等待期間角色消失"));
		return true;
	}
	if (!Target->IsAttacking() && !Player->IsAttacking() && Target->IsInNormalGroundState() && Player->IsInNormalGroundState())
	{
		Continue();
		return true;
	}
	if (FPlatformTime::Seconds() - StartTime > 5.0)
	{
		Test->AddError(TEXT("停用 AI 後 5 秒內未完整收尾並落地"));
		return true;
	}
	return false;
}

/** 打包版實際預約 Y 並追蹤交接，等待兩招完整收尾後檢查各自的傷害與清理。 */
DEFINE_LATENT_AUTOMATION_COMMAND_FIVE_PARAMETER(FTndaWaitForHitCommand, FAutomationTestBase*, Test, TWeakObjectPtr<AFightingCpuCharacter>, Cpu, double, StartTime, bool, bSubmitted, bool, bLinked);
bool FTndaWaitForHitCommand::Update()
{
	AFightingCpuCharacter* Target = Cpu.Get();
	AFightingCharacter* Attacker = Target ? Target->GetOpponent() : nullptr;
	if (Attacker && Attacker->CurrentAttack.Id == 1 && Attacker->IsCommandPreorderOpen() && !bSubmitted)
	{
		Test->TestEqual(TEXT("非 Editor 預約 Y"), Attacker->SubmitCommand(TEXT("Y"), {}), EFightingCommandResult::Buffered);
		bSubmitted = true;
	}
	if (Attacker && Attacker->CurrentAttack.Id == 3) { bLinked = true; }
	// 依遊戲實際播放等待；額外 wall-clock 上限只防測試卡住，不驅動攻擊或預約。
	if (FPlatformTime::Seconds() - StartTime < 5.0 && Attacker && Attacker->IsAttacking())
	{
		return false;
	}
	Test->TestTrue(TEXT("已透過正式 Notify 完成 X→Y"), bSubmitted && bLinked);
	if (Test->TestNotNull(TEXT("CPU 仍存在"), Target))
	{
		const UFightingHealthComponent* Health = Target->GetHealthComponent();
		Test->TestNotNull(TEXT("CPU 有生命值元件"), Health);
		if (Health)
		{
			Test->TestEqual(TEXT("X 扣 10、Y 獨立扣 20，合計 30"), Health->CurrentHealth, 70);
		}
		Test->TestFalse(TEXT("攻擊已完整收尾"), Target->GetOpponent() ? Target->GetOpponent()->IsAttacking() : true);
		Test->TestNull(TEXT("完整收尾 Hitbox 已關閉"), Attacker ? Attacker->GetActiveHitbox() : nullptr);
		Test->TestTrue(TEXT("完整收尾不殘留預約"), Attacker && Attacker->GetCommandBuffer().Attack.IsNone());
	}
	return true;
}

/** 等前一次取消的淡出完整收尾且雙方落地後，由 1P 出 X 並排入命中檢查；3 秒內無法起手視為失敗。 */
DEFINE_LATENT_AUTOMATION_COMMAND_FOUR_PARAMETER(FTndaStartHitAttackCommand, FAutomationTestBase*, Test, TWeakObjectPtr<AFightingPlayerCharacter>, Player, TWeakObjectPtr<AFightingCpuCharacter>, Cpu, double, StartTime);
bool FTndaStartHitAttackCommand::Update()
{
	AFightingPlayerCharacter* Attacker = Player.Get();
	AFightingCpuCharacter* Target = Cpu.Get();
	if (!Attacker || !Target)
	{
		Test->AddError(TEXT("角色在等待起手期間消失"));
		return true;
	}
	if (Attacker->IsAttacking() || Target->IsAttacking() || !Attacker->IsInNormalGroundState())
	{
		if (FPlatformTime::Seconds() - StartTime > 3.0)
		{
			Test->AddError(TEXT("3 秒內未回到可出招狀態"));
			return true;
		}
		return false;
	}
	Test->TestTrue(TEXT("1P 於 100 cm 站位出 X"), Attacker->TryExecuteCommand(TEXT("X"), {}));
	ADD_LATENT_AUTOMATION_COMMAND(FTndaWaitForHitCommand(Test, Cpu, FPlatformTime::Seconds(), false, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTndaCommandRuntimeTest,
	"TndaFighter.DataTable.RuntimeSmoke",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** 僅在非 Editor 遊戲執行檔測試已 cook 的正式表、短名資產及兩名角色共用入口。 */
bool FTndaCommandRuntimeTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Game) { World = Context.World(); break; }
	}
	if (!TestNotNull(TEXT("非 Editor 遊戲 World 已啟動"), World)) { return false; }
	FTndaCommand Command;
	TestTrue(TEXT("沒有 Editor 驗證仍能整理與選 X"), UTndaCommandReader::TrySelectCommand(World->GetGameInstance(), TEXT("X"), {}, Command));
	TestEqual(TEXT("正式 X 列 ID"), Command.Id, 1);
	TestTrue(TEXT("正式 Link=4,3 已 cook"), Command.Link == TArray<int32>({4, 3}));
	TestNotNull(TEXT("短名 AM01 已被 cook 並可載入"), Command.Montage.Get());
	TestTrue(TEXT("非 Editor 可選 Y"), UTndaCommandReader::TrySelectCommand(World->GetGameInstance(), TEXT("Y"), {}, Command));
	TestEqual(TEXT("正式 Y 列 ID"), Command.Id, 3);
	TestNotNull(TEXT("短名 AM02 已被 cook 並可載入"), Command.Montage.Get());
	TestTrue(TEXT("6,X 仍可獨立起手"), UTndaCommandReader::TrySelectCommand(World->GetGameInstance(), TEXT("X"), {6}, Command));
	TestEqual(TEXT("6,X 是 ID 2／AM03"), Command.Id, 2);
	TestNotNull(TEXT("AM03 已 cook"), LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Fighting/Anims/AM_Attack_03.AM_Attack_03")));
	AFightingPlayerCharacter* Player = nullptr;
	AFightingCpuCharacter* Cpu = nullptr;
	for (TActorIterator<AFightingPlayerCharacter> It(World); It; ++It) { Player = *It; break; }
	for (TActorIterator<AFightingCpuCharacter> It(World); It; ++It) { Cpu = *It; break; }
	if (!TestNotNull(TEXT("玩家已生成"), Player) || !TestNotNull(TEXT("CPU 已生成"), Cpu)) { return false; }
	AFightingCpuController* CpuController = Cast<AFightingCpuController>(Cpu->GetController());
	if (!TestNotNull(TEXT("CPU 有正式 Controller"), CpuController)) { return false; }
	CpuController->SetAIEnabled(false);
	// -NullRHI 不渲染；必須在等待既有攻擊前就啟用 Pose Tick，讓淡出、Notify 與後續命中都可完成。
	Player->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Cpu->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (Cpu->IsAttacking() || Player->IsAttacking() || !Cpu->IsInNormalGroundState() || !Player->IsInNormalGroundState())
	{
		// Automation 的測試實例存續至整個 latent queue 結束；由成員範圍保留合法的 RunTest 呼叫。
		ADD_LATENT_AUTOMATION_COMMAND(FTndaWaitForRuntimeSmokeReady(this, Cpu, FPlatformTime::Seconds(), [this]() { RunTest(FString()); }));
		return true;
	}
	TestFalse(TEXT("非 Editor 無匹配不建立攻擊"), Player->TryExecuteCommand(TEXT("Z"), {}));
	TestTrue(TEXT("非 Editor 玩家資料驅動播放成功"), Player->TryExecuteCommand(TEXT("X"), {}));
	TestEqual(TEXT("玩家取得正式列快照"), Player->CurrentAttack.Id, 1);
	TestEqual(TEXT("CameraShot None 招式不要求主構圖"), Player->GetActiveCameraShotRequest().Shot, ECombatCameraShot::None);
	Player->CurrentAttack.CameraShot = static_cast<ECombatCameraShot>(255);
	TestEqual(TEXT("角色保留損壞的 CameraShot 數值供 Director 診斷"), static_cast<uint8>(Player->GetActiveCameraShotRequest().Shot), static_cast<uint8>(255));
	Player->CurrentAttack.CameraShot = ECombatCameraShot::None;
	TestTrue(TEXT("非 Editor CPU 不需鍵盤即可出招"), Cpu->TryExecuteCommand(TEXT("Y"), {}));
	TestEqual(TEXT("CPU 取得正式列快照"), Cpu->CurrentAttack.Id, 3);
	TestEqual(TEXT("UpperBodyCloseUp 在播放期間保持主構圖 request"), Cpu->GetActiveCameraShotRequest().Shot, ECombatCameraShot::UpperBodyCloseUp);
	TestTrue(TEXT("兩者共用同一 GI"), Player->GetGameInstance() == Cpu->GetGameInstance());
	Player->CancelAttack();
	Cpu->CancelAttack();
	// 已 cook 的 DT_Damage 可查表；100 cm 相對站位由 1P 出 X→Y，延遲命令驗證逐招重新計算命中集合。
	FTndaDamage Damage;
	TestTrue(TEXT("非 Editor 可查 Damage ID 1"), UTndaDamageReader::TryGetDamage(World->GetGameInstance(), 1, Damage));
	TestEqual(TEXT("正式 Damage ID 1 扣血量"), Damage.Damage, 10);
	TestFalse(TEXT("不存在的 Damage ID 查表失敗"), UTndaDamageReader::TryGetDamage(World->GetGameInstance(), 99, Damage));
	TestEqual(TEXT("CPU 進場為滿血"), Cpu->GetHealthComponent()->CurrentHealth, 100);
	TestNotNull(TEXT("Command 副本帶 Hitbox 元件"), Player->FindHitbox(TEXT("hand_r")));
	TestNotNull(TEXT("CPU 有 Hurtbox 元件"), Cpu->FindHurtbox(TEXT("pelvis")));
	// 擺位後由 latent command 等取消淡出完整收尾；PIE 驗收使用相同站位（1P 面向 +Y，CPU 在前方 100 cm）。
	Player->SetActorLocation(FVector(1800.0, 1663.0, 302.1), false, nullptr, ETeleportType::TeleportPhysics);
	Cpu->SetActorLocation(FVector(1800.0, 1763.0, 302.15), false, nullptr, ETeleportType::TeleportPhysics);
	Player->GetCharacterMovement()->StopMovementImmediately();
	Cpu->GetCharacterMovement()->StopMovementImmediately();
	ADD_LATENT_AUTOMATION_COMMAND(FTndaStartHitAttackCommand(this, Player, Cpu, FPlatformTime::Seconds()));
	return true;
}

#endif
