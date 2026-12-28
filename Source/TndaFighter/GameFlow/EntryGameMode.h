// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "UI/TndaUILayerStack.h"
#include "TndaMatchTypes.h"
#include "EntryGameMode.generated.h"

class UTndaEntryMenuWidget;

UCLASS()
class AEntryGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AEntryGameMode();
	/** 只有仍持有頂層憑證且未進入退出等待時接受開始，致命清層後的舊事件無效。
	 *  Request 為主選單選到的對戰模式（單人／雙人／挑戰），原樣交給 GameFlow 保管。 */
	void HandleMatchRequested(const FTndaMatchRequest& Request);
	/** 有效頂層只接受一次退出意圖，等待 click 播畢再離開。 */
	void HandleExitRequested();
	/** 只有有效頂層的選取變更可播音效；被致命框取代後不受理舊事件。 */
	void HandleSelectionChanged();

protected:
	/** 建立入口畫面並推入本機玩家介面層；輸入模式與兩階段焦點由堆疊負責。 */
	virtual void BeginPlay() override;
	/** 先彈出入口層，再解除事件與移除 Widget，避免已移除的畫面持有輸入。 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** 只借用跨 World 的本機玩家堆疊；EndPlay 不重新解析可能已切換的 Controller。 */
	TWeakObjectPtr<UTndaUILayerStack> UILayerStack;
	/** 本次入口畫面的層憑證；結束時顯式彈出並清空。 */
	FTndaUILayerHandle MenuLayer;
	/** 等離開按鈕的 click 播畢再退出；等待中若憑證失效，不可繞過致命框確認。 */
	void QuitFromMenu();
	/** 唯一入口 WBP 的硬引用供 Cook 收錄；不引用戰鬥資源或另一份原生版面。 */
	UPROPERTY()
	TSubclassOf<UTndaEntryMenuWidget> MenuWidgetClass;
	/** 屬於當前 PlayerController／World；EndPlay 解除事件、移除 viewport 並清空 GC 引用。 */
	UPROPERTY(Transient)
	TObjectPtr<UTndaEntryMenuWidget> MenuWidget;
	/** 只延後一次退出，不允許等待期間再開始對戰。 */
	FTimerHandle ExitTimer;
	/** 真實秒期限；World timer 在 Slate 長幀後提早到期時，仍等完整 click 時長。無音效保持零。 */
	double ExitNotBefore = 0.0;
	/** 退出音效等待期間拒絕重複操作。 */
	bool bExitRequested = false;
};
