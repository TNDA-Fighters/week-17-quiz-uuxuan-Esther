// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
class UWidget;
class SWidget;
class USystemMessageBox;

/** 內部平台邊界；正式版操作 Controller／Slate，測試版只記錄可觀察副作用。 */
class ITndaUILayerAdapter
{
public:
	/** 允許透過介面釋放正式與測試實作。 */
	virtual ~ITndaUILayerAdapter() = default;
	/** 設定 UIOnly 與游標；Slate 輸入模式必須使用與立即回焦相同的目標，避免下一幀覆寫快照焦點。 */
	virtual void ApplyUI(TSharedPtr<SWidget> Target, bool bShowCursor) = 0;
	/** 將鍵盤焦點交給指定 Widget。 */
	virtual void Focus(UWidget* Target) = 0;
	/** 借用目前 Slate 鍵盤焦點；不保活即將卸載的畫面。 */
	virtual TWeakPtr<SWidget> CaptureFocus() = 0;
	/** 恢復仍存活的 Slate 焦點快照。 */
	virtual void RestoreFocus(TSharedPtr<SWidget> Target) = 0;
	/** 回到 GameOnly、隱藏游標並把焦點交還 viewport。 */
	virtual void ApplyGame() = 0;
	/** 延到下一個 CoreTicker Tick；呼叫者須自行防止過期層搶回焦點。 */
	virtual void NextTick(TFunction<void()> Callback) = 0;
	/** 使用目前本機 Controller 建立展示物件；失敗回空，不保留跨 World 的 owner。 */
	virtual USystemMessageBox* CreateMessage(TSubclassOf<USystemMessageBox> WidgetClass) = 0;
	/** 加入本機 viewport 並回報是否成功；文字及確認行為由堆疊管理。 */
	virtual bool AddMessage(USystemMessageBox* Message) = 0;
	/** 從 viewport 移除堆疊建立的展示物件；不執行確認行為。 */
	virtual void RemoveMessage(USystemMessageBox* Message) = 0;
	/** 只枚舉目前 World、目前 LocalPlayer 的 viewport 根，涵蓋純戰鬥時沒有操作層的 HUD。 */
	virtual TArray<UWidget*> GetViewportRoots() = 0;
	/** 取得停用前原值，避免彈出時誤開原本已停用的背景。 */
	virtual bool IsRootEnabled(UWidget* Root) const = 0;
	/** 啟停根 Widget；不改可見性、viewport 成員資格或 World 暫停。 */
	virtual void SetRootEnabled(UWidget* Root, bool bEnabled) = 0;
};
