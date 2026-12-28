// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SystemMessageBox.generated.h"

class UButton;
class UTextBlock;
class USystemMessageBox;

/** 呼叫端提供的確認後行為；一般訊息由介面層堆疊清理舊畫面後最多執行一次。 */
DECLARE_DYNAMIC_DELEGATE(FSystemMessageConfirmed);
/** 帶來源身分的確認通知，供擁有者忽略已移除訊息框的過期事件。 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSystemMessageBoxConfirmed, USystemMessageBox*, Source);

/** 共用單確認訊息框；只展示文字、攔截外點與離開焦點的按鍵，不讀戰鬥資料。 */
UCLASS(Abstract, meta=(DisableNativeTick))
class TNDAFIGHTER_API USystemMessageBox : public UUserWidget
{
	GENERATED_BODY()
public:
	/** 建立後設定本次文字；不保存／執行呼叫端業務 callback，也不自行加入 viewport。 */
	void SetMessage(const FText& Title, const FText& Message);
	/** 進入模態時交給介面層堆疊的唯一焦點目標；WBP 必須提供同名按鈕。 */
	UButton* GetConfirmButton() const { return ConfirmButton; }
	/** 同一 instance 的確認僅發布一次；一般訊息由介面層堆疊移除視窗與復原輸入，致命流程由 GameFlow 接收。 */
	UPROPERTY()
	FSystemMessageBoxConfirmed OnConfirmed;
protected:
	/** 每個 instance 接一次確認事件，重掛載不增加訂閱。 */
	virtual void NativeOnInitialized() override;
	/** 遮罩外點只取回確認焦點，消耗滑鼠事件，不關閉視窗。 */
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	/** Esc、Tab 與方向鍵留在唯一確認操作；Enter／Space 交給按鈕正常啟動。 */
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	/** WBP 可調版面的標題，內容由 SetMessage 傳入。 */
	UPROPERTY(BlueprintReadOnly, Category="System UI", meta=(BindWidget))
	TObjectPtr<UTextBlock> TitleText;
	/** WBP 可調版面的訊息，不含任何戰鬥判定。 */
	UPROPERTY(BlueprintReadOnly, Category="System UI", meta=(BindWidget))
	TObjectPtr<UTextBlock> MessageText;
	/** 唯一關閉操作；遮罩與 Esc 都不發布確認。 */
	UPROPERTY(BlueprintReadOnly, Category="System UI", meta=(BindWidget))
	TObjectPtr<UButton> ConfirmButton;
private:
	/** 已送出後不再發布，避免同次快速點擊重入擁有者。 */
	bool bConfirmationSent = false;
	/** 先關閉本 instance 的確認閘門，再發布帶身分事件。 */
	UFUNCTION()
	void HandleConfirmClicked();
};
