// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/TndaUILayerStack.h"
#include "UI/Private/TndaUILayerAdapter.h"
#include "UI/SystemMessageBox.h"
#include "UI/Tests/TndaMessageConfirmationRecorder.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Input/SButton.h"

/** 測試只替換平台邊界；斷言均經公開 Push／Pop 與平台輸出進行。 */
struct FTndaUILayerStackTestAccess
{
	/** 在未推入任何層前安裝記錄器，不向擁有者公開測試 API。 */
	static void Install(UTndaUILayerStack* Stack, TSharedPtr<ITndaUILayerAdapter> Adapter) { Stack->Adapter = MoveTemp(Adapter); }
};

/** 記錄輸入目標與延後工作，讓 Automation 不需要真正的 PIE 或 Slate 視窗。 */
class FRecordingUILayerAdapter : public ITndaUILayerAdapter
{
public:
	/** 平台目前接收的焦點；不讀取堆疊內部。 */
	UWidget* Focused = nullptr;
	/** 模擬玩家改選後的 Slate 焦點；弱參照讓測試能模擬快照消失。 */
	TWeakPtr<SWidget> SlateFocus;
	/** UIOnly 寫入 Slate 的目標；與立即回焦分開記錄，避免 fake 漏掉下一幀覆寫。 */
	TWeakPtr<SWidget> InputModeFocus;
	/** 擷取外部平台焦點。 */
	virtual TWeakPtr<SWidget> CaptureFocus() override { return SlateFocus; }
	/** 記錄堆疊還給平台的快照。 */
	virtual void RestoreFocus(TSharedPtr<SWidget> Target) override { SlateFocus = Target; }
	/** 是否已切回 GameOnly 並交還 viewport。 */
	bool bGame = true;
	/** 最後要求的游標狀態。 */
	bool bCursor = false;
	/** 明確保留下一 Tick 回呼，供測試控制時序。 */
	TArray<TFunction<void()>> Pending;
	/** 記錄公開操作要求的焦點序列；用以確認補焦點沒有讓舊層搶回輸入。 */
	TArray<UWidget*> FocusHistory;
	/** 套用 UI 輸入狀態。 */
	virtual void ApplyUI(TSharedPtr<SWidget> Target, bool bShowCursor) override { InputModeFocus = Target; bGame = false; bCursor = bShowCursor; }
	/** 記錄焦點目標。 */
	virtual void Focus(UWidget* Target) override { Focused = Target; FocusHistory.Add(Target); }
	/** 以空焦點表示 viewport 已重新持有遊戲輸入。 */
	virtual void ApplyGame() override { bGame = true; bCursor = false; Focused = nullptr; }
	/** 排入可控制的下一 Tick。 */
	virtual void NextTick(TFunction<void()> Callback) override { Pending.Add(MoveTemp(Callback)); }
	/** 使用正式展示類別及 BindWidget；只有 viewport 掛載改用記錄，不需建立 PIE。 */
	virtual USystemMessageBox* CreateMessage(TSubclassOf<USystemMessageBox> WidgetClass) override
	{
		USystemMessageBox* Message = NewObject<USystemMessageBox>(GetTransientPackage(), WidgetClass);
		Message->Initialize();
		CreatedMessages.Add(Message);
		return Message;
	}
	/** 已建立的真實 Widget，供外部確認事件及展示文字觀察。 */
	TArray<USystemMessageBox*> CreatedMessages;
	/** 模擬 viewport 成員資格，確認 callback 可觀察舊框已移除。 */
	TSet<USystemMessageBox*> VisibleMessages;
	/** 模擬成功加入畫面。 */
	virtual bool AddMessage(USystemMessageBox* Message) override { VisibleMessages.Add(Message); return true; }
	/** 記錄畫面移除；不替堆疊解除事件，讓重複確認能驗證真正的生命週期。 */
	virtual void RemoveMessage(USystemMessageBox* Message) override { VisibleMessages.Remove(Message); }
	/** 平台已顯示但未成為操作層的根。 */
	TArray<UWidget*> ViewportRoots;
	/** 回傳明確設定的 viewport fixture，不讀堆疊內部。 */
	virtual TArray<UWidget*> GetViewportRoots() override { return ViewportRoots; }
	/** 使用真實 Widget enabled，觀察與正式平台相同的副作用。 */
	virtual bool IsRootEnabled(UWidget* Root) const override { return Root->GetIsEnabled(); }
	/** 僅記錄平台要求的啟停，不替堆疊決定覆蓋規則。 */
	virtual void SetRootEnabled(UWidget* Root, bool bEnabled) override { Root->SetIsEnabled(bEnabled); }
	/** 只執行本輪已排入的工作，模擬下一 Tick 的外部時序。 */
	void Tick()
	{
		TArray<TFunction<void()>> Work = MoveTemp(Pending);
		Pending.Reset();
		for (TFunction<void()>& Callback : Work) { Callback(); }
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTndaUILayerPushPopTest,
	"TndaFighter.UI.LayerStack.PushPop", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 最上層持有輸入；依序彈出回到前層，最後回 GameOnly 與 viewport。 */
bool FTndaUILayerPushPopTest::RunTest(const FString& Parameters)
{
	ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
	UTndaUILayerStack* Stack = NewObject<UTndaUILayerStack>(Player);
	TSharedPtr<FRecordingUILayerAdapter> Adapter = MakeShared<FRecordingUILayerAdapter>();
	FTndaUILayerStackTestAccess::Install(Stack, Adapter);
	UButton* Menu = NewObject<UButton>();
	UButton* Dialog = NewObject<UButton>();
	const FTndaUILayerHandle MenuHandle = Stack->Push({Menu, Menu, true, TEXT("Menu")});
	TestTrue(TEXT("主選單推入成功"), MenuHandle.IsValid());
	TestEqual(TEXT("主選單立即取得焦點"), Adapter->Focused, static_cast<UWidget*>(Menu));
	TestTrue(TEXT("主選單顯示游標"), Adapter->bCursor);
	const FTndaUILayerHandle DialogHandle = Stack->Push({Dialog, Dialog, true, TEXT("Dialog")});
	TestEqual(TEXT("上層取得焦點"), Adapter->Focused, static_cast<UWidget*>(Dialog));
	TestTrue(TEXT("彈出上層"), Stack->Pop(DialogHandle));
	TestEqual(TEXT("回到下層"), Adapter->Focused, static_cast<UWidget*>(Menu));
	TestTrue(TEXT("彈出主選單"), Stack->Pop(MenuHandle));
	TestTrue(TEXT("空堆疊回 GameOnly"), Adapter->bGame);
	TestFalse(TEXT("空堆疊隱藏游標"), Adapter->bCursor);
	TestNull(TEXT("空堆疊焦點交 viewport"), Adapter->Focused);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTndaUILayerDeferredFocusTest,
	"TndaFighter.UI.LayerStack.DeferredFocusLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 主選單首 Tick 補焦點；快速開關上層後，過期 handle 與回呼都不能干擾仍可操作的畫面。 */
bool FTndaUILayerDeferredFocusTest::RunTest(const FString& Parameters)
{
	ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
	UTndaUILayerStack* Stack = NewObject<UTndaUILayerStack>(Player);
	TSharedPtr<FRecordingUILayerAdapter> Adapter = MakeShared<FRecordingUILayerAdapter>();
	FTndaUILayerStackTestAccess::Install(Stack, Adapter);
	UButton* Menu = NewObject<UButton>();
	UButton* First = NewObject<UButton>();
	UButton* Second = NewObject<UButton>();
	const FTndaUILayerHandle MenuHandle = Stack->Push({Menu, Menu, true, TEXT("Menu")});
	TestEqual(TEXT("推入立即設焦點一次"), Adapter->FocusHistory.Num(), 1);
	Adapter->Tick();
	TestEqual(TEXT("下一 Tick 再補一次焦點"), Adapter->FocusHistory.Num(), 2);
	TestEqual(TEXT("補焦點仍是主選單"), Adapter->Focused, static_cast<UWidget*>(Menu));
	const FTndaUILayerHandle FirstHandle = Stack->Push({First, First, true, TEXT("First")});
	const FTndaUILayerHandle SecondHandle = Stack->Push({Second, Second, true, TEXT("Second")});
	const int32 BeforeTick = Adapter->FocusHistory.Num();
	Adapter->Tick();
	TestEqual(TEXT("同 Tick 推入多層只補最上層焦點"), Adapter->FocusHistory.Num(), BeforeTick + 1);
	TestEqual(TEXT("舊層不搶焦"), Adapter->Focused, static_cast<UWidget*>(Second));
	TestTrue(TEXT("非頂層可先結束"), Stack->Pop(FirstHandle));
	TestEqual(TEXT("移除非頂層不改變輸入"), Adapter->Focused, static_cast<UWidget*>(Second));
	TestTrue(TEXT("移除頂層回主選單"), Stack->Pop(SecondHandle));
	AddExpectedError(TEXT("UI layer pop ignored: invalid handle"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("過期 handle 忽略"), Stack->Pop(SecondHandle));
	TestFalse(TEXT("空 handle 忽略"), Stack->Pop({}));
	TestEqual(TEXT("無效操作不影響主選單"), Adapter->Focused, static_cast<UWidget*>(Menu));
	const FTndaUILayerHandle ClosingHandle = Stack->Push({First, First, true, TEXT("Closing")});
	Stack->Pop(ClosingHandle);
	Stack->Pop(MenuHandle);
	const int32 BeforeClosedTick = Adapter->FocusHistory.Num();
	Adapter->Tick();
	TestEqual(TEXT("全關閉後舊回呼不再設焦點"), Adapter->FocusHistory.Num(), BeforeClosedTick);
	TestTrue(TEXT("全關閉保持遊戲輸入"), Adapter->bGame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTndaUILayerResultPauseTest,
	"TndaFighter.UI.LayerStack.ResultPauseLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 結算改選後開關暫停保留實際焦點；失效快照退回預設，模態不可重疊。 */
bool FTndaUILayerResultPauseTest::RunTest(const FString& Parameters)
{
	ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
	UTndaUILayerStack* Stack = NewObject<UTndaUILayerStack>(Player);
	TSharedPtr<FRecordingUILayerAdapter> Adapter = MakeShared<FRecordingUILayerAdapter>();
	FTndaUILayerStackTestAccess::Install(Stack, Adapter);
	UButton* Rematch = NewObject<UButton>();
	UButton* Resume = NewObject<UButton>();
	const FTndaUILayerHandle Result = Stack->Push({Rematch, Rematch, true, TEXT("Result")});
	Adapter->Tick();
	TSharedPtr<SWidget> SelectedMenu = SNew(SButton);
	Adapter->SlateFocus = SelectedMenu;
	const FTndaUILayerHandle Pause = Stack->Push({Resume, Rematch, true, TEXT("Pause"), true});
	Adapter->SlateFocus.Reset();
	AddExpectedError(TEXT("UI layer push rejected: modal"), EAutomationExpectedErrorFlags::Contains, 1);
	const FTndaUILayerHandle Rejected = Stack->Push({Resume, Rematch, true, TEXT("Message"), true});
	TestFalse(TEXT("第二個模態被拒絕"), Rejected.IsValid());
	Stack->Pop(Pause);
	TestTrue(TEXT("恢復玩家原本選到的回主選單"), Adapter->SlateFocus.Pin() == SelectedMenu);
	TestTrue(TEXT("輸入模式使用相同快照，下一幀不覆寫成預設按鈕"), Adapter->InputModeFocus.Pin() == SelectedMenu);
	TestFalse(TEXT("已彈出憑證立即失效"), Pause.IsValid());
	// 同一結算畫面再開暫停，這次原 Slate Widget 已卸載。
	const FTndaUILayerHandle Again = Stack->Push({Resume, Rematch, true, TEXT("Pause"), true});
	SelectedMenu.Reset();
	Adapter->SlateFocus.Reset();
	Stack->Pop(Again);
	TestEqual(TEXT("快照失效改回預設再來一局"), Adapter->Focused, static_cast<UWidget*>(Rematch));
	TestTrue(TEXT("快照失效時輸入模式亦回預設按鈕"), Adapter->InputModeFocus.Pin() == Rematch->TakeWidget());
	Stack->Pop(Result);
	TestTrue(TEXT("離開所有操作後回純遊戲"), Adapter->bGame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTndaUILayerMessageTest,
	"TndaFighter.UI.LayerStack.MessageLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 結算上顯示訊息，確認先還原背景並移除舊框；行為重開的新框不受舊確認影響。 */
bool FTndaUILayerMessageTest::RunTest(const FString& Parameters)
{
	ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
	UTndaUILayerStack* Stack = NewObject<UTndaUILayerStack>(Player);
	TSharedPtr<FRecordingUILayerAdapter> Adapter = MakeShared<FRecordingUILayerAdapter>();
	FTndaUILayerStackTestAccess::Install(Stack, Adapter);
	TSubclassOf<USystemMessageBox> MessageClass = LoadClass<USystemMessageBox>(nullptr, TEXT("/Game/UI/WBP_SystemMessageBox.WBP_SystemMessageBox_C"));
	if (!TestNotNull(TEXT("正式訊息框類別存在"), MessageClass.Get())) { return false; }
	UButton* ResultRoot = NewObject<UButton>();
	const FTndaUILayerHandle Result = Stack->Push({ResultRoot, ResultRoot, true, TEXT("Result")});
	Adapter->Tick();
	TSharedPtr<SWidget> SelectedMenu = SNew(SButton);
	Adapter->SlateFocus = SelectedMenu;
	int32 Confirmations = 0;
	FTndaUILayerHandle Next;
	USystemMessageBox* FirstWidget = nullptr;
	const FTndaUILayerHandle First = Stack->ShowMessage(MessageClass, FText::FromString(TEXT("Title")), FText::FromString(TEXT("Message")), [&]()
	{
		++Confirmations;
		TestTrue(TEXT("確認行為前已返回結算層"), Result.IsActive());
		TestTrue(TEXT("確認行為前已恢復背景"), ResultRoot->GetIsEnabled());
		TestFalse(TEXT("確認行為前舊框已移出畫面"), Adapter->VisibleMessages.Contains(FirstWidget));
		TestTrue(TEXT("確認行為前回到玩家原選取"), Adapter->SlateFocus.Pin() == SelectedMenu);
		Next = Stack->ShowMessage(MessageClass, FText::GetEmpty(), FText::GetEmpty(), [&]() { ++Confirmations; }, TEXT("NextMessage"));
	}, TEXT("FirstMessage"));
	if (!TestTrue(TEXT("結算上成功顯示訊息"), First.IsActive())) { Stack->Pop(Result); return false; }
	FirstWidget = Adapter->CreatedMessages.Last();
	TestNotNull(TEXT("正式訊息框具有確認按鈕"), FirstWidget->GetConfirmButton());
	TestEqual(TEXT("文字經操作傳入展示層"), CastChecked<UTextBlock>(FirstWidget->GetWidgetFromName(TEXT("MessageText")))->GetText().ToString(), FString(TEXT("Message")));
	TestFalse(TEXT("不同根的結算不能接收點擊"), ResultRoot->GetIsEnabled());
	TestEqual(TEXT("訊息確認按鈕持有焦點"), Adapter->Focused, static_cast<UWidget*>(FirstWidget->GetConfirmButton()));
	FirstWidget->OnConfirmed.Broadcast(FirstWidget);
	TestEqual(TEXT("確認行為執行一次"), Confirmations, 1);
	TestFalse(TEXT("舊框憑證失效"), First.IsValid());
	TestTrue(TEXT("行為內重開成功"), Next.IsActive());
	TestFalse(TEXT("新框仍覆蓋背景"), ResultRoot->GetIsEnabled());
	USystemMessageBox* NextWidget = Adapter->CreatedMessages.Last();
	FirstWidget->OnConfirmed.Broadcast(FirstWidget);
	TestEqual(TEXT("連點舊確認不再執行"), Confirmations, 1);
	TestTrue(TEXT("新框不受舊清理影響"), Adapter->VisibleMessages.Contains(NextWidget));
	TestEqual(TEXT("新框持有焦點"), Adapter->Focused, static_cast<UWidget*>(NextWidget->GetConfirmButton()));
	Stack->Pop(Next);
	TestFalse(TEXT("擁有者彈出亦移除訊息"), Adapter->VisibleMessages.Contains(NextWidget));
	TestTrue(TEXT("彈出後恢復結算背景"), ResultRoot->GetIsEnabled());
	TestEqual(TEXT("直接彈出不執行確認行為"), Confirmations, 1);
	Stack->Pop(Result);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTndaUILayerRootTest,
	"TndaFighter.UI.LayerStack.RootLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 同根暫停與不同根覆蓋保留原 enabled；也涵蓋沒有操作層的戰鬥 HUD，拒絕訊息不得先建立畫面。 */
bool FTndaUILayerRootTest::RunTest(const FString& Parameters)
{
	ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
	UTndaUILayerStack* Stack = NewObject<UTndaUILayerStack>(Player);
	TSharedPtr<FRecordingUILayerAdapter> Adapter = MakeShared<FRecordingUILayerAdapter>();
	FTndaUILayerStackTestAccess::Install(Stack, Adapter);
	TSubclassOf<USystemMessageBox> MessageClass = LoadClass<USystemMessageBox>(nullptr, TEXT("/Game/UI/WBP_SystemMessageBox.WBP_SystemMessageBox_C"));
	if (!TestNotNull(TEXT("正式訊息框類別存在"), MessageClass.Get())) { return false; }
	UButton* HUD = NewObject<UButton>();
	UButton* Resume = NewObject<UButton>();
	UButton* DisabledBackground = NewObject<UButton>();
	DisabledBackground->SetIsEnabled(false);
	Adapter->ViewportRoots = {HUD, DisabledBackground};
	const FTndaUILayerHandle Result = Stack->Push({HUD, HUD, true, TEXT("Result")});
	const FTndaUILayerHandle Pause = Stack->Push({Resume, HUD, true, TEXT("Pause"), true});
	TestTrue(TEXT("結算與暫停同根不互相停用"), HUD->GetIsEnabled());
	AddExpectedError(TEXT("UI layer push rejected: modal"), EAutomationExpectedErrorFlags::Contains, 1);
	const FTndaUILayerHandle Rejected = Stack->ShowMessage(MessageClass, FText::GetEmpty(), FText::GetEmpty(), {}, TEXT("RejectedMessage"));
	TestFalse(TEXT("暫停中訊息操作被拒絕"), Rejected.IsValid());
	TestEqual(TEXT("拒絕前沒有建立多餘畫面"), Adapter->CreatedMessages.Num(), 0);
	TestTrue(TEXT("拒絕不干擾暫停"), Pause.IsActive());
	Stack->Pop(Pause);
	TestTrue(TEXT("同根暫停彈出保持根可用"), HUD->GetIsEnabled());
	TestFalse(TEXT("原本停用的背景不被誤開"), DisabledBackground->GetIsEnabled());

	UButton* MiddleRoot = NewObject<UButton>();
	UButton* TopRoot = NewObject<UButton>();
	const FTndaUILayerHandle Middle = Stack->Push({MiddleRoot, MiddleRoot, true, TEXT("Middle")});
	const FTndaUILayerHandle Top = Stack->Push({TopRoot, TopRoot, true, TEXT("Top")});
	TestFalse(TEXT("不同根下層被覆蓋"), HUD->GetIsEnabled());
	TestFalse(TEXT("中層亦被頂層覆蓋"), MiddleRoot->GetIsEnabled());
	Stack->Pop(Middle);
	TestFalse(TEXT("非頂層先彈出不提早開啟仍被覆蓋的 HUD"), HUD->GetIsEnabled());
	TestTrue(TEXT("已離開堆疊的中層恢復原值"), MiddleRoot->GetIsEnabled());
	TestTrue(TEXT("非頂層清理不改頂層資格"), Top.IsActive());
	Stack->Pop(Top);
	TestTrue(TEXT("最後覆蓋移除才恢復 HUD"), HUD->GetIsEnabled());
	Stack->Pop(Result);

	const FTndaUILayerHandle Message = Stack->ShowMessage(MessageClass, FText::GetEmpty(), FText::GetEmpty(), {}, TEXT("CombatMessage"));
	if (!TestTrue(TEXT("純戰鬥空堆疊可以顯示訊息"), Message.IsActive())) { return false; }
	TestFalse(TEXT("空堆疊也停用已在 viewport 的 HUD"), HUD->GetIsEnabled());
	TestFalse(TEXT("原本 disabled 的 viewport 根仍停用"), DisabledBackground->GetIsEnabled());
	Stack->Pop(Message);
	TestTrue(TEXT("訊息關閉後恢復戰鬥 HUD"), HUD->GetIsEnabled());
	TestFalse(TEXT("訊息關閉不能改寫背景原 disabled 值"), DisabledBackground->GetIsEnabled());
	TestTrue(TEXT("空堆疊恢復純遊戲輸入"), Adapter->bGame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTndaUILayerFatalTest,
	"TndaFighter.UI.LayerStack.FatalLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 正式致命 WBP 經既有清空後推入取代一般訊息；保留根的原始 enabled，舊確認及補焦點不得影響新層。 */
bool FTndaUILayerFatalTest::RunTest(const FString& Parameters)
{
	ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
	UTndaUILayerStack* Stack = NewObject<UTndaUILayerStack>(Player);
	TSharedPtr<FRecordingUILayerAdapter> Adapter = MakeShared<FRecordingUILayerAdapter>();
	FTndaUILayerStackTestAccess::Install(Stack, Adapter);
	TSubclassOf<USystemMessageBox> MessageClass = LoadClass<USystemMessageBox>(nullptr, TEXT("/Game/UI/WBP_SystemMessageBox.WBP_SystemMessageBox_C"));
	if (!TestNotNull(TEXT("正式訊息框類別存在"), MessageClass.Get())) { return false; }
	UButton* HUD = NewObject<UButton>();
	UButton* DisabledBackground = NewObject<UButton>();
	DisabledBackground->SetIsEnabled(false);
	// 一般訊息仍用原資產；致命層另外建立正式 WBP，不以假按鈕取代其 BindWidget 焦點契約。
	TSubclassOf<USystemMessageBox> FatalClass = LoadClass<USystemMessageBox>(nullptr, TEXT("/Game/UI/WBP_FatalMessageBox.WBP_FatalMessageBox_C"));
	if (!TestNotNull(TEXT("正式致命訊息框類別存在"), FatalClass.Get())) { return false; }
	USystemMessageBox* Fatal = Adapter->CreateMessage(FatalClass);
	if (!TestNotNull(TEXT("致命訊息框提供確認焦點"), Fatal->GetConfirmButton())) { return false; }
	Adapter->ViewportRoots = {HUD, DisabledBackground};
	const FTndaUILayerHandle Result = Stack->Push({HUD, HUD, true, TEXT("Result")});
	int32 Confirmations = 0;
	const FTndaUILayerHandle Message = Stack->ShowMessage(MessageClass, FText::GetEmpty(), FText::GetEmpty(), [&]() { ++Confirmations; }, TEXT("Message"));
	if (!TestTrue(TEXT("致命前一般訊息存在"), Message.IsActive())) { return false; }
	USystemMessageBox* OldMessage = Adapter->CreatedMessages.Last();
	const FTndaUILayerHandle FatalHandle = Stack->ClearThenPush({Fatal->GetConfirmButton(), Fatal, true, TEXT("Fatal"), true});
	TestTrue(TEXT("致命層取代既有模態"), FatalHandle.IsActive());
	// 從正式按鈕入口觀察公開事件，不直接廣播 OnConfirmed 或讀取內部確認旗標。
	UTndaMessageConfirmationRecorder* Recorder = NewObject<UTndaMessageConfirmationRecorder>();
	Fatal->OnConfirmed.AddUniqueDynamic(Recorder, &UTndaMessageConfirmationRecorder::Record);
	Fatal->GetConfirmButton()->OnClicked.Broadcast();
	Fatal->GetConfirmButton()->OnClicked.Broadcast();
	TestEqual(TEXT("致命確認連點只發布一次事件"), Recorder->Count, 1);
	Fatal->OnConfirmed.RemoveDynamic(Recorder, &UTndaMessageConfirmationRecorder::Record);
	TestFalse(TEXT("結算憑證失效"), Result.IsValid());
	TestFalse(TEXT("一般訊息憑證失效"), Message.IsValid());
	TestFalse(TEXT("自建訊息已移除"), Adapter->VisibleMessages.Contains(OldMessage));
	OldMessage->OnConfirmed.Broadcast(OldMessage);
	TestEqual(TEXT("被清除訊息的舊確認不執行"), Confirmations, 0);
	TestFalse(TEXT("致命層持續停用 HUD"), HUD->GetIsEnabled());
	Adapter->Tick();
	TestEqual(TEXT("舊 next-tick 不搶致命焦點"), Adapter->Focused, static_cast<UWidget*>(Fatal->GetConfirmButton()));
	if (FatalHandle.IsValid())
	{
		Stack->Pop(FatalHandle);
		TestTrue(TEXT("清後只剩致命層，彈出即回 GameOnly"), Adapter->bGame);
		TestTrue(TEXT("恢復清空前 HUD 原始 enabled"), HUD->GetIsEnabled());
		TestFalse(TEXT("原本停用背景不被誤開"), DisabledBackground->GetIsEnabled());
	}
	return true;
}

#endif
