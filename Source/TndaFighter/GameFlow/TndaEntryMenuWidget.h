// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TndaEntryMenuWidget.generated.h"

class AEntryGameMode;
class UButton;

/** 入口選單頁面；只供選單內部使用，不進反射。新增挑戰時只改挑戰頁清單，主頁不變。 */
enum class ETndaEntryMenuPage : uint8 { Main, Challenge };

/** Entry 的輸入與選取介接；唯一 WBP 管理版面，不承擔載入、取消或退出等待流程。 */
UCLASS(Abstract)
class TNDAFIGHTER_API UTndaEntryMenuWidget : public UUserWidget
{

	GENERATED_BODY()

public:
	/** GameMode 建立後指定弱引用；任一必要按鈕缺少或啟用 Is Focusable 時失敗。初始停在主頁〈單人對戰〉且不播放音效。 */
	bool InitializeMenu(AEntryGameMode* Mode);
	/** 離開 entry 時先解除來源事件與 owner，再移除 viewport；不延長舊 World 壽命。 */
	void ReleaseMenu();

protected:
	/** 每個 instance 只訂閱一次；按鈕不取得鍵盤焦點，方向鍵與 Enter 統一由本 Widget 處理。 */
	virtual void NativeOnInitialized() override;
	/** Up／Left 往前、Down／Right／Tab 往後，只在目前頁按鈕之間循環；Enter 確認。不新增 Space／Esc 操作。 */
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	/** 主頁第一項〈單人對戰〉：1P 對 CPU 的一般規則。沿用教材原本的 `Start` 名稱。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> Start;
	/** 主頁第二項〈雙人對戰〉：同一把鍵盤，2P 操作原本的 CPU 角色。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> Versus;
	/** 主頁第三項〈挑戰關卡〉：只切換到挑戰頁，不開始對戰。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> Challenge;
	/** 主頁最後一項〈離開遊戲〉；與開始共用 GameMode 命令入口，等待與防重入由 GameMode 決定。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> Exit;
	/** 挑戰頁：挑戰 1 倒數加倍・半血開局；WBP 預設 Collapsed。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> ChallengeFastHalf;
	/** 挑戰頁：挑戰 2 把鐵壁逼出場；WBP 預設 Collapsed。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> ChallengeIronWall;
	/** 挑戰頁：挑戰 3 限時血量戰；WBP 預設 Collapsed。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> ChallengeTimedHp;
	/** 挑戰頁最後一項〈返回〉：回主頁並停在〈挑戰關卡〉；WBP 預設 Collapsed。 */
	UPROPERTY(BlueprintReadOnly, Category="Entry UI", meta=(BindWidget))
	TObjectPtr<UButton> Back;
	/** 選取時的按鈕色乘數由 WBP Class Defaults 編輯，不在原生層維護視覺常數。 */
	UPROPERTY(EditDefaultsOnly, Category="Entry UI")
	FLinearColor SelectedColor = FLinearColor::White;
	/** 未選取時的按鈕色乘數；Designer 的 Button Style 仍負責各滑鼠狀態的 brush。 */
	UPROPERTY(EditDefaultsOnly, Category="Entry UI")
	FLinearColor UnselectedColor = FLinearColor::White;

private:
	/** 不把 Widget 的 viewport／Slate 持有鏈連回舊 GameMode／World。 */
	TWeakObjectPtr<AEntryGameMode> Owner;
	/** 僅保存目前 UI 頁面與選項；不複製 GameFlow 的準備或退出狀態。 */
	ETndaEntryMenuPage CurrentPage = ETndaEntryMenuPage::Main;
	int32 SelectedIndex = 0;
	/** 依頁面回傳由上到下的按鈕順序；導覽、確認與 hover 都以此為準。 */
	TArray<UButton*> GetPageButtons(ETndaEntryMenuPage Page) const;
	/** 全部按鈕（兩頁合併），供訂閱、解除與初始化檢查共用。 */
	TArray<UButton*> GetAllButtons() const;
	/** 切換頁面：只顯示該頁按鈕並選取指定項；bNotify 決定是否播選項切換音效。 */
	void ShowPage(ETndaEntryMenuPage Page, int32 Index, bool bNotify);
	/** 初始選取靜默；每次方向鍵或滑鼠重新移入即使同項也只發布一次選取音效。 */
	void SelectItem(int32 Index, bool bNotify);
	/** 依按鈕身分執行動作；點擊與 Enter 共用，確保兩種操作結果相同。 */
	void ActivateButton(UButton* Button);
	/** 點擊回呼：Dynamic 委派沒有參數，只能各自轉送到 ActivateButton。 */
	UFUNCTION()
	void HandleStartClicked();
	UFUNCTION()
	void HandleVersusClicked();
	UFUNCTION()
	void HandleChallengeClicked();
	UFUNCTION()
	void HandleExitClicked();
	UFUNCTION()
	void HandleChallengeFastHalfClicked();
	UFUNCTION()
	void HandleChallengeIronWallClicked();
	UFUNCTION()
	void HandleChallengeTimedHpClicked();
	UFUNCTION()
	void HandleBackClicked();
	/** 滑鼠移入同步選取及 Widget 焦點，停留不重播；之後鍵盤切換以該項為起點。 */
	UFUNCTION()
	void HandleStartHovered();
	UFUNCTION()
	void HandleVersusHovered();
	UFUNCTION()
	void HandleChallengeHovered();
	UFUNCTION()
	void HandleExitHovered();
	UFUNCTION()
	void HandleChallengeFastHalfHovered();
	UFUNCTION()
	void HandleChallengeIronWallHovered();
	UFUNCTION()
	void HandleChallengeTimedHpHovered();
	UFUNCTION()
	void HandleBackHovered();
	/** hover 共用：找出按鈕在目前頁的位置後選取；不在目前頁（已收合）則忽略。 */
	void HoverButton(UButton* Button);
};
