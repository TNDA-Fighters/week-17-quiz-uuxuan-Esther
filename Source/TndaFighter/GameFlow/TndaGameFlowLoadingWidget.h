// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TndaGameFlowLoadingWidget.generated.h"

class UButton;
class UProgressBar;
class UTextBlock;
class UTndaGameFlowSubsystem;

/** WBP 的資料與取消接點；版面完全由 WBP 編輯，不持有 World 或載入資源。 */
UCLASS(Abstract)
class TNDAFIGHTER_API UTndaGameFlowLoadingWidget : public UUserWidget
{

	GENERATED_BODY()

public:
	/** 填入建立時資料；即時版只弱引用流程，快照版填值後不再讀取流程。缺少控件時回傳 false。 */
	bool InitializePresentation(UTndaGameFlowSubsystem* Flow, const FText& InitialStageText, bool bInteractive);

protected:
	/** 每個 instance 接一次按鈕事件，取消資格仍由 GameFlow 判定。 */
	virtual void NativeOnInitialized() override;
	/** 只在 GameThread 的即時 instance 更新；沒有自己的階段或非同步狀態。 */
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	/** 子按鈕取得焦點後仍可用 Esc 取消；切圖後流程會拒絕取消。 */
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	/** Designer 保留名稱與型別即可自由改變布局、字型與樣式；文字由流程餵入。 */
	UPROPERTY(BlueprintReadOnly, Category="Loading UI", meta=(BindWidget))
	TObjectPtr<UTextBlock> StageText;
	/** 真實批次進度；失敗時與計數文字一併隱藏。 */
	UPROPERTY(BlueprintReadOnly, Category="Loading UI", meta=(BindWidget))
	TObjectPtr<UProgressBar> Progress;
	/** GameFlow 已格式化的完成數、百分比及資源名稱。 */
	UPROPERTY(BlueprintReadOnly, Category="Loading UI", meta=(BindWidget))
	TObjectPtr<UTextBlock> ProgressText;
	/** 按鈕樣式與內容由 WBP 定義；只有正式 loading 期間可見。 */
	UPROPERTY(BlueprintReadOnly, Category="Loading UI", meta=(BindWidget))
	TObjectPtr<UButton> Cancel;

private:
	/** 不延長 GameInstance／World 生命週期；靜態 instance 不保存流程引用。 */
	TWeakObjectPtr<UTndaGameFlowSubsystem> Owner;
	/** 尚未進入批次時的建立文字，不是另一份流程狀態。 */
	FText InitialStage;
	/** 填值與可見性共用同一套規則；快照建立時只呼叫一次。 */
	void RefreshPresentation(UTndaGameFlowSubsystem* Flow, bool bInteractive);
	/** 滑鼠與鍵盤都轉送既有取消入口，不自行切圖或釋放資源。 */
	UFUNCTION()
	void HandleCancelClicked();
};
