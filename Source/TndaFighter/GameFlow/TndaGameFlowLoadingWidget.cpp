// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "TndaGameFlowLoadingWidget.h"
#include "TndaGameFlowSubsystem.h"
#include "Components/Button.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "InputCoreTypes.h"

void UTndaGameFlowLoadingWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	if (Cancel) { Cancel->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleCancelClicked); }
}

bool UTndaGameFlowLoadingWidget::InitializePresentation(UTndaGameFlowSubsystem* Flow, const FText& InitialStageText, bool bInteractive)
{
	if (!Flow || !StageText || !Progress || !ProgressText || !Cancel) { return false; }
	InitialStage = InitialStageText;
	Owner = bInteractive ? Flow : nullptr;
	RefreshPresentation(Flow, bInteractive);
	return true;
}

void UTndaGameFlowLoadingWidget::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);
	if (auto* Flow = Owner.Get()) { RefreshPresentation(Flow, true); }
}

void UTndaGameFlowLoadingWidget::RefreshPresentation(UTndaGameFlowSubsystem* Flow, bool bInteractive)
{
	FText Title = InitialStage;
	const bool bFailed = bInteractive && Flow->IsFailurePresented();
	if (bInteractive)
	{
		if (bFailed) { Title = FText::FromString(TEXT("載入失敗")); }
		else if (Flow->IsStageTravelPending() && Flow->IsMatchRequestActive()) { Title = FText::FromString(TEXT("進入對戰")); }
		else
		{
			switch (Flow->GetCombatPreparationState())
			{
			case ETndaCombatPreparationState::LoadingTables: Title = FText::FromString(TEXT("載入場地、角色與資料表")); break;
			case ETndaCombatPreparationState::LoadingMontages: Title = FText::FromString(TEXT("載入招式動畫")); break;
			case ETndaCombatPreparationState::Ready: Title = FText::FromString(TEXT("載入完成，準備進入對戰")); break;
			default: break;
			}
		}
	}
	StageText->SetText(Title);
	Progress->SetPercent(Flow->GetLoadingPhaseProgress());
	ProgressText->SetText(Flow->GetLoadingProgressText());
	const ESlateVisibility ProgressVisibility = bFailed ? ESlateVisibility::Collapsed : ESlateVisibility::Visible;
	Progress->SetVisibility(ProgressVisibility);
	ProgressText->SetVisibility(ProgressVisibility);
	Cancel->SetVisibility(bInteractive && Flow->CanCancelLoading() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

void UTndaGameFlowLoadingWidget::HandleCancelClicked()
{
	if (auto* Flow = Owner.Get()) { Flow->CancelLoadingFromUI(); }
}

FReply UTndaGameFlowLoadingWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape && Owner.IsValid())
	{
		HandleCancelClicked();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
