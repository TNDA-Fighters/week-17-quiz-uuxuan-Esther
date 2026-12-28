// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "EntryGameMode.h"
#include "EntryPreviewActor.h"
#include "TndaGameFlowSubsystem.h"
#include "Camera/CameraActor.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TndaEntryMenuWidget.h"
#include "UObject/ConstructorHelpers.h"
#include "TimerManager.h"
#include "TndaFighter.h"

AEntryGameMode::AEntryGameMode()
{
	DefaultPawnClass = nullptr;
	static ConstructorHelpers::FClassFinder<UTndaEntryMenuWidget> MenuClass(TEXT("/Game/UI/WBP_EntryMenu"));
	MenuWidgetClass = MenuClass.Class;
}

void AEntryGameMode::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	APlayerController* Controller = UGameplayStatics::GetPlayerController(World, 0);
	UGameViewportClient* GameViewport = World->GetGameViewport();
	if (!Controller || !GameViewport) { return; }
	if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>()) { Flow->PlayEntryMusic(); }

	// 場景由 entry.umap 保存；數量錯誤只報出關卡配置問題，不在執行時補生掩蓋它。
	TArray<AActor*> PreviewActors;
	UGameplayStatics::GetAllActorsOfClass(World, AEntryPreviewActor::StaticClass(), PreviewActors);
	if (PreviewActors.Num() != 1)
	{
		UE_LOG(LogTndaFighter, Error, TEXT("entry.umap requires exactly one EntryPreviewActor; found %d"), PreviewActors.Num());
	}
	TArray<AActor*> Cameras;
	UGameplayStatics::GetAllActorsOfClass(World, ACameraActor::StaticClass(), Cameras);
	if (Cameras.Num() == 1)
	{
		Controller->SetViewTarget(Cameras[0]);
	}
	else
	{
		UE_LOG(LogTndaFighter, Error, TEXT("entry.umap requires exactly one CameraActor; found %d"), Cameras.Num());
	}
	MenuWidget = CreateWidget<UTndaEntryMenuWidget>(Controller, MenuWidgetClass);
	if (!MenuWidget || !MenuWidget->InitializeMenu(this))
	{
		UE_LOG(LogTndaFighter, Error, TEXT("Entry UI requires WBP_EntryMenu with Start, Versus, Challenge, Exit, ChallengeFastHalf, ChallengeIronWall, ChallengeTimedHp and Back buttons"));
		MenuWidget = nullptr;
		return;
	}
	MenuWidget->AddToViewport(20);
	if (ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer())
	{
		UILayerStack = LocalPlayer->GetSubsystem<UTndaUILayerStack>();
		if (UILayerStack.IsValid())
		{
			MenuLayer = UILayerStack->Push({MenuWidget.Get(), MenuWidget.Get(), true, TEXT("EntryGameMode")});
		}
	}
}

void AEntryGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(ExitTimer);
	if (UILayerStack.IsValid() && MenuLayer.IsValid()) { UILayerStack->Pop(MenuLayer); }
	MenuLayer = {};
	UILayerStack.Reset();
	if (MenuWidget)
	{
		MenuWidget->ReleaseMenu();
		MenuWidget->RemoveFromParent();
		MenuWidget = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AEntryGameMode::HandleMatchRequested(const FTndaMatchRequest& Request)
{
	if (bExitRequested || !MenuLayer.IsActive()) { return; }
	UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
	if (!Flow || !Flow->BeginMatchFromEntry(GetWorld(), Request))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("Entry start ignored: a preparation request is already active or viewport is unavailable"));
	}
}

void AEntryGameMode::HandleExitRequested()
{
	if (bExitRequested || !MenuLayer.IsActive()) { return; }
	bExitRequested = true;
	UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
	const float ClickSeconds = Flow ? Flow->PlayMenuClick() : 0.0f;
	if (ClickSeconds > 0.0f)
	{
		// Slate 操作後的長幀可能整段計入 World timer；真實期限避免短音尚未播完就退出。
		ExitNotBefore = FPlatformTime::Seconds() + ClickSeconds;
		GetWorldTimerManager().SetTimer(ExitTimer, this, &ThisClass::QuitFromMenu, ClickSeconds, false);
	}
	else { QuitFromMenu(); }
}

void AEntryGameMode::HandleSelectionChanged()
{
	if (bExitRequested || !MenuLayer.IsActive()) { return; }
	if (UTndaGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>())
	{
		if (!Flow->IsMatchRequestActive()) { Flow->PlayMenuItemChange(); }
	}
}

void AEntryGameMode::QuitFromMenu()
{
	if (!MenuLayer.IsActive()) { return; }
	const double Remaining = ExitNotBefore - FPlatformTime::Seconds();
	if (Remaining > 0.0)
	{
		GetWorldTimerManager().SetTimer(ExitTimer, this, &ThisClass::QuitFromMenu, static_cast<float>(Remaining), false);
		return;
	}
	UKismetSystemLibrary::QuitGame(this, UGameplayStatics::GetPlayerController(this, 0), EQuitPreference::Quit, false);
}
