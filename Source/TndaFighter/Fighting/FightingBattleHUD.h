// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateTypes.h"
#include "FightingHUDState.h"
#include "FightingBattleHUD.generated.h"

class UProgressBar;
class UTextBlock;
class UBorder;
class UButton;
class UCanvasPanel;
class UMaterialInterface;

/** 正式 Battle HUD 的展示基底；Controller 傳入快照，WBP 編輯版面，不輪詢戰鬥資料。 */
UCLASS(Abstract)
class TNDAFIGHTER_API UFightingBattleHUD : public UUserWidget
{
	GENERATED_BODY()
public:
	/** 固定 Player 左、CPU 右；快照同步取消舊延遲，正式扣血則先更新即時層。 */
	void ShowHealth(bool bPlayer, int32 Current, int32 Maximum, bool bImmediate = false);

	/** 純規則（healthbar-feedback）：真的掉血（非立即同步的下降）且結果仍高於低血量門檻時才震動。 */
	static bool ShouldShakeHealthBar(bool bDecrease, float Percent, float LowRatio);
	/** 純規則：血量比例 ≤ 門檻即為低血量警示。 */
	static bool IsLowHealth(float Percent, float LowRatio);
	/** 純規則：受擊震動的水平偏移 A × (1 − t/T) × sin(2πft)；t 不在 [0, T) 時為 0。 */
	static float EvaluateHealthShakeOffset(float Elapsed, float Duration, float Amplitude, float Frequency);
	/** 格式化正式時間／提示並依比分點亮勝場格；有效終局顯示按鈕，pending 收起，不自行計分或計時。 */
	void ShowState(const FFightingHUDState& Snapshot);
	/** 終局按鈕只發布使用者意圖；受理及輸入生命週期由 Controller 管理。 */
	DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRematchRequested);
	UPROPERTY()
	FRematchRequested OnRematchRequested;
	/** 結算／暫停選單的回主選單意圖；Controller 決定導覽。 */
	UPROPERTY()
	FRematchRequested OnMenuRequested;
	/** 結果介面使用 UIOnly，Esc 意圖由 Widget 轉送給 Controller。 */
	UPROPERTY()
	FRematchRequested OnPauseRequested;
	/** 暫停選單的離開意圖；Controller 復原 World 與輸入。 */
	UPROPERTY()
	FRematchRequested OnResumeRequested;
	/** 滑鼠移入或鍵盤切換時發布；初始／恢復焦點不發布。 */
	UPROPERTY()
	FRematchRequested OnSelectionChanged;
	/** 顯示 WBP 內建遮罩且保留原焦點供堆疊快照；缺少綁定時失敗。 */
	bool SetPauseMenuVisible(bool bVisible);
	/** Controller 設定初始／返回焦點，同步視覺提示但不播切換聲。 */
	void FocusMenuButton(UButton* Button);
	/** 目前畫面選取操作；回焦快照由介面層堆疊管理。 */
	UButton* GetSelectedButton() const { return SelectedButton.Get(); }
	/** 暫停選單的預設操作為下方〈離開〉。 */
	UButton* GetResumeButton() const { return ResumeButton; }
	/** 關閉訊息框後的結果畫面焦點目標。 */
	UButton* GetMenuButton() const { return MenuButton; }
	/** Controller 切入結果操作時指定的預設焦點；WBP 必須提供同名按鈕。 */
	UButton* GetRematchButton() const { return RematchButton; }

protected:
	/** 每個 instance 只接一次按鈕，不因移除再掛載而累加 callback。 */
	virtual void NativeOnInitialized() override;
	/** UIOnly 中攔截選單切換及單次啟動；暫停中 Esc 等同離開並忽略長按重複。 */
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	/** 暫停遮罩外點只取回離開焦點並消耗事件。 */
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	/** 同步 Slate 焦點提示及紅色延遲層；World 暫停時只更新 UI 焦點。 */
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	/** 只在有效整場終局可操作；中間回合與 Reset pending 收起。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UButton> RematchButton;
	/** 與再戰同時顯示；暫停層以遮罩及活動按鈕範圍攔截，系統訊息則停用整個 HUD。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UButton> MenuButton;
	/** WBP Designer 中的全畫面暫停層，預設 Collapsed，置於戰鬥內容上方。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UCanvasPanel> PauseOverlay;
	/** 暫停層上方的回主選單操作，不與結算按鈕共用 widget。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UButton> PauseMenuButton;
	/** 暫停層下方的離開操作；只關閉暫停層。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UButton> ResumeButton;
	/** WBP 必須提供同名血條；填滿方向、顏色及尺寸由設計版面保存。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UProgressBar> PlayerHealthBar;
	/** 玩家紅色延遲層；方向與即時層一致，黑色底圖由 WBP 保存。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UProgressBar> PlayerDamageBar;
	/** CPU 的固定右側血條；Blueprint 可讀取呈現值，資料仍由 Controller 推送。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UProgressBar> CpuHealthBar;
	/** CPU 紅色延遲層；方向與即時層一致，黑色底圖由 WBP 保存。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UProgressBar> CpuDamageBar;
	/** 正上方倒數；不可用顯示破折號，避免把 Reset 當成到期。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UTextBlock> TimerText;
	/** 中央提示；每次快照直接取代文字，無舊延遲回呼可清掉新內容。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UTextBlock> PromptText;
	/** 挑戰 3：1P 血條下方的累計傷害；WBP 沒有此元件時不顯示。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerDamageScoreText;
	/** 挑戰 3：CPU（2P）血條下方的累計傷害；WBP 沒有此元件時不顯示。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> CpuDamageScoreText;
	/** 1P 被打中時的命中分類標籤（破招／截擊／確反），跟隨角色頭頂；WBP 沒有此元件時不顯示（combo-scaling-counter）。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerHitClassText;
	/** CPU（2P）被打中時的命中分類標籤，跟隨角色頭頂；WBP 沒有此元件時不顯示。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> CpuHitClassText;
	/** 玩家第一勝靠中央、第二勝靠外側；位置由 WBP 決定。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UBorder> PlayerWinInner;
	/** 玩家第二勝格。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UBorder> PlayerWinOuter;
	/** CPU 第一勝格，同樣由中央向外點亮。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UBorder> CpuWinInner;
	/** CPU 第二勝格。 */
	UPROPERTY(BlueprintReadOnly, Category="Fighting UI", meta=(BindWidget))
	TObjectPtr<UBorder> CpuWinOuter;
	/** WBP Class Defaults 的得勝格顏色；只影響展示，不是比分來源。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI")
	FLinearColor WinColor = FLinearColor(0.9f, 0.035f, 0.035f, 1.0f);
	/** WBP Class Defaults 的未得勝格顏色。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI")
	FLinearColor EmptyWinColor = FLinearColor(0.08f, 0.08f, 0.08f, 1.0f);

private:
	/** 依角色最近一次被命中的分類更新頭頂標籤：1 秒內顯示並投影到頭頂上方，否則收起。 */
	void UpdateHitClassLabel(UTextBlock* Label, const class AFightingCharacter* Fighter) const;
	/** UI 選取狀態不依賴 World 時間，暫停時仍可變更。 */
	bool bPauseMenuVisible = false;
	bool bResultButtonsVisible = false;
	/** 防止同一暫停層的重複啟動；重新開啟才解除。 */
	bool bPauseActionSent = false;
	TWeakObjectPtr<UButton> SelectedButton;
	/** 保存 Designer 樣式，選取提示只覆蓋目前 instance。 */
	TMap<UButton*, FButtonStyle> MenuButtonStyles;
	/** 只接受目前可操作的一對按鈕；必要時發出一次切換音效意圖。 */
	void SelectMenuButton(UButton* Button, bool bPlaySound);
	/** 金色底與外框表示唯一選取，避免滑鼠懸停與鍵盤焦點各亮一個。 */
	void UpdateMenuFocusVisuals();
	/** 回傳目前模式的上下按鈕，不允許跨到被遮蔽的結算操作。 */
	void GetActiveMenuButtons(UButton*& First, UButton*& Second) const;
	/** 滑鼠移入同步鍵盤選取；停留不再發布音效。 */
	UFUNCTION()
	void HandleRematchHovered();
	UFUNCTION()
	void HandleMenuHovered();
	UFUNCTION()
	void HandlePauseMenuHovered();
	UFUNCTION()
	void HandleResumeHovered();
	/** 暫停返回與恢復只發布意圖，World 操作由 Controller 完成。 */
	UFUNCTION()
	void HandlePauseMenuClicked();
	UFUNCTION()
	void HandleResumeClicked();
	struct FHealthBarAnimationState
	{
		float TargetPercent = 1.0f;
		float TrailingPercent = 1.0f;
		float DelayRemaining = 0.0f;
		bool bInitialized = false;
		/** 受擊震動已經過的秒數；小於 0 代表沒有在震動（healthbar-feedback）。 */
		float ShakeElapsed = -1.0f;
		/** 目前是否套用低血量警示樣式。 */
		bool bLowHealth = false;
		/** 第一次進入警示前保存的原始樣式與填色，解除時還原。 */
		bool bSavedStyle = false;
		FProgressBarStyle SavedStyle;
		FLinearColor SavedFillColor = FLinearColor::White;
	};

	/** 切換即時層的低血量樣式：警示時填色改用材質（未指定材質時改紅色），解除時還原原樣式。 */
	void ApplyLowHealthStyle(UProgressBar* Bar, FHealthBarAnimationState& State, bool bLow) const;
	/** 以 World 時間推進單側受擊震動，兩層血條一起水平位移。 */
	void AdvanceHealthShake(UProgressBar* HealthBar, UProgressBar* DamageBar, FHealthBarAnimationState& State, float DeltaSeconds) const;

	/** 推進單側延遲層；DeltaSeconds 已是 World 時間。 */
	static void AdvanceDamageBar(UProgressBar* Bar, FHealthBarAnimationState& State, float DeltaSeconds);
	FHealthBarAnimationState PlayerHealthState;
	FHealthBarAnimationState CpuHealthState;

protected:
	/** 受擊震動總秒數（healthbar-feedback，Week 15 課堂實作）。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI|Health Feedback", meta=(ClampMin="0.01", Units="s"))
	float HealthShakeSeconds = 0.25f;
	/** 受擊震動初始振幅（UI 單位）。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI|Health Feedback", meta=(ClampMin="0.0"))
	float HealthShakeAmplitude = 8.0f;
	/** 受擊震動頻率（Hz）。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI|Health Feedback", meta=(ClampMin="0.0"))
	float HealthShakeFrequency = 30.0f;
	/** 低血量門檻：血量比例 > 此值時受擊震動、≤ 此值時改用警示材質（測驗頁規定 15%）。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI|Health Feedback", meta=(ClampMin="0.0", ClampMax="1.0"))
	float LowHealthRatio = 0.15f;
	/** 低血量時即時層改用的 UI 材質；未指定時改用紅色填色備援。 */
	UPROPERTY(EditDefaultsOnly, Category="Fighting UI|Health Feedback")
	TObjectPtr<UMaterialInterface> LowHealthFillMaterial;

private:
	/** 轉送點擊／鍵盤啟動；不讀比分或直接重設角色。 */
	UFUNCTION()
	void HandleRematchClicked();
	/** 只轉送導覽意圖，不切換場景或清除比分。 */
	UFUNCTION()
	void HandleMenuClicked();
};
