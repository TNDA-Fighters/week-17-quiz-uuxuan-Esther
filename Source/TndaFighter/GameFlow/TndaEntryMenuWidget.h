// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TndaEntryMenuWidget.generated.h"

class AEntryGameMode;
class UButton;

/** Entry 的輸入與選取介接；唯一 WBP 管理版面，不承擔載入、取消或退出等待流程。 */
UCLASS(Abstract)
class TNDAFIGHTER_API UTndaEntryMenuWidget : public UUserWidget
{

	GENERATED_BODY()

public:
	/** GameMode 建立後指定弱引用；必要按鈕缺少或啟用 Is Focusable 時失敗。初始選取不播放音效。 */
	bool InitializeMenu(AEntryGameMode* Mode);
	/** 離開 entry 時先解除來源事件與 owner，再移除 viewport；不延長舊 World 壽命。 */
	void ReleaseMenu();

protected:
	/** 每個 instance 只訂閱一次；按鈕不取得鍵盤焦點，方向鍵與 Enter 統一由本 Widget 處理。 */
	virtual void NativeOnInitialized() override;
	/** 保留 Up／Down／Left／Right／Tab 切換與 Enter 確認，不新增 Space／Esc 操作。 */
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	/** WBP Designer 保留名稱、型別與 Is Variable；樣式與內容皆由 WBP 設計。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> Start;
	/** 與開始按鈕共用既有 GameMode 命令入口，等待與防重入仍由 GameMode 決定。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> Exit;
	/** 選取時的按鈕色乘數由 WBP Class Defaults 編輯，不在原生層維護視覺常數。 */
	UPROPERTY(EditDefaultsOnly, Category="Entry UI")
	FLinearColor SelectedColor = FLinearColor::White;
	/** 未選取時的按鈕色乘數；Designer 的 Button Style 仍負責各滑鼠狀態的 brush。 */
	UPROPERTY(EditDefaultsOnly, Category="Entry UI")
	FLinearColor UnselectedColor = FLinearColor::White;

private:
	/** 不把 Widget 的 viewport／Slate 持有鏈連回舊 GameMode／World。 */
	TWeakObjectPtr<AEntryGameMode> Owner;
	/** 僅保存目前 UI 選項；不複製 GameFlow 的準備或退出狀態。 */
	bool bStartSelected = true;
	/** 初始選取靜默；每次方向鍵或滑鼠重新移入即使同項也只發布一次選取音效。 */
	void SelectItem(bool bSelectStart, bool bNotify);
	/** 轉送開始命令；不跳過 GameMode 的退出等待與 GameFlow 的準備判定。 */
	UFUNCTION()
	void HandleStartClicked();
	/** 轉送退出命令，不自行建立 timer 或結束程序。 */
	UFUNCTION()
	void HandleExitClicked();
	/** 滑鼠移入同步選取及 Widget 焦點，停留不重播。 */
	UFUNCTION()
	void HandleStartHovered();
	/** 滑鼠移入離開項後，鍵盤切換以該項為起點。 */
	UFUNCTION()
	void HandleExitHovered();
};
