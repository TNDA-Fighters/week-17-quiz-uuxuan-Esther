// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "TndaUILayerStack.h"
#include "SystemMessageBox.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/Button.h"
#include "Private/TndaUILayerAdapter.h"
#include "Components/Widget.h"
#include "Containers/Ticker.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/PlayerController.h"
#include "TndaFighter.h"

namespace
{
	/** 每次操作重新解析目前 Controller，避免 LocalPlayer 跨 World 保留舊 Controller。 */
	class FPlayerUILayerAdapter final : public ITndaUILayerAdapter
	{
	public:
		/** 僅借用本機玩家；Subsystem 與 adapter 不反向保活彼此。 */
		explicit FPlayerUILayerAdapter(ULocalPlayer* InPlayer) : Player(InPlayer) {}
		/** 設定 UIOnly 與不鎖定滑鼠，畫面配置仍由擁有者負責。 */
		virtual void ApplyUI(TSharedPtr<SWidget> Target, bool bShowCursor) override
		{
			if (APlayerController* Controller = GetController())
			{
				FInputModeUIOnly Mode;
				Mode.SetWidgetToFocus(Target).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
				Controller->SetInputMode(Mode);
				Controller->bShowMouseCursor = bShowCursor;
			}
		}
		/** 本專案只有一名本機鍵盤玩家；沿用既有選單的鍵盤焦點，讓實體鍵盤與 PIE 測試走同一入口。 */
		virtual void Focus(UWidget* Target) override
		{
			if (GetController()) { Target->SetKeyboardFocus(); }
		}
		/** 保留真實鍵盤焦點，不用擁有者的預設按鈕猜測選取。 */
		virtual TWeakPtr<SWidget> CaptureFocus() override
		{
			return FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetKeyboardFocusedWidget() : TSharedPtr<SWidget>();
		}
		/** 與原本 SetKeyboardFocus 使用同一鍵盤焦點路徑。 */
		virtual void RestoreFocus(TSharedPtr<SWidget> Target) override
		{
			if (GetController() && FSlateApplication::IsInitialized()) { FSlateApplication::Get().SetKeyboardFocus(Target); }
		}
		/** 輸入模式與 viewport 焦點一起復原，避免鍵盤仍停在已移除 UI。 */
		virtual void ApplyGame() override
		{
			if (APlayerController* Controller = GetController())
			{
				Controller->SetInputMode(FInputModeGameOnly());
				Controller->bShowMouseCursor = false;
				if (FSlateApplication::IsInitialized())
				{
					if (TSharedPtr<FSlateUser> User = Player->GetSlateUser())
					{
						FSlateApplication::Get().SetUserFocusToGameViewport(User->GetUserIndex());
					}
				}
			}
		}
		/** CoreTicker 在 World 暫停時仍會執行；不讓暫停選單的補焦點卡在 World timer。 */
		virtual void NextTick(TFunction<void()> Callback) override
		{
			FTSTicker::GetCoreTicker().AddTicker(TEXT("UILayerFocus"), 0.0f,
				[Callback = MoveTemp(Callback)](float) { Callback(); return false; });
		}
		/** 訊息與當次 Controller 同 World，不延用跨圖前的建立者。 */
		virtual USystemMessageBox* CreateMessage(TSubclassOf<USystemMessageBox> WidgetClass) override
		{
			APlayerController* Controller = GetController();
			return Controller ? CreateWidget<USystemMessageBox>(Controller, WidgetClass) : nullptr;
		}
		/** 沿用既有一般訊息框的 viewport 高度，掛載失敗由核心清理。 */
		virtual bool AddMessage(USystemMessageBox* Message) override { Message->AddToViewport(100); return Message->IsInViewport(); }
		/** 畫面移除不等同確認，不在平台層執行呼叫端行為。 */
		virtual void RemoveMessage(USystemMessageBox* Message) override { Message->RemoveFromParent(); }
		/** 未推入任何層的戰鬥 HUD 也屬背景；嚴格限制玩家與 World，避免影響其他 PIE／玩家。 */
		virtual TArray<UWidget*> GetViewportRoots() override
		{
			TArray<UWidget*> Roots;
			if (!Player.IsValid() || !Player->GetWorld()) { return Roots; }
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Player->GetWorld(), Widgets, UUserWidget::StaticClass(), true);
			for (UUserWidget* Widget : Widgets)
			{
				if (IsValid(Widget) && Widget->IsInViewport() && Widget->GetWorld() == Player->GetWorld()
					&& Widget->GetOwningLocalPlayer() == Player.Get()) { Roots.Add(Widget); }
			}
			return Roots;
		}
		/** 保存畫面擁有者原先設定，彈出不能一律設為 true。 */
		virtual bool IsRootEnabled(UWidget* Root) const override { return Root->GetIsEnabled(); }
		/** 只停用根的互動，不改畫面內容。 */
		virtual void SetRootEnabled(UWidget* Root, bool bEnabled) override { Root->SetIsEnabled(bEnabled); }
	private:
		/** 不延長 LocalPlayer 的生命週期。 */
		TWeakObjectPtr<ULocalPlayer> Player;
		/** 舊 World 清理後沒有 Controller 時，平台操作自然略過。 */
		APlayerController* GetController() const
		{
			return Player.IsValid() ? Player->GetPlayerController(Player->GetWorld()) : nullptr;
		}
	};
}

bool FTndaUILayerHandle::IsValid() const
{
	const UTndaUILayerStack* OwnerStack = Stack.Get();
	return OwnerStack && OwnerStack->Layers.ContainsByPredicate([this](const UTndaUILayerStack::FLayer& Layer)
	{
		return Layer.Handle.Id == Id;
	});
}

bool FTndaUILayerHandle::IsActive() const
{
	const UTndaUILayerStack* OwnerStack = Stack.Get();
	return IsValid() && OwnerStack->Layers.Last().Handle.Id == Id
		&& OwnerStack->Layers.Last().Desc.FocusTarget.IsValid() && OwnerStack->Layers.Last().Desc.RootWidget.IsValid();
}

FTndaUILayerHandle UTndaUILayerStack::Push(const FTndaUILayerDesc& Desc)
{
	if (!Desc.FocusTarget.IsValid() || !Desc.RootWidget.IsValid())
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("UI layer push ignored: invalid widget owner=%s"), *Desc.Owner.ToString());
		return {};
	}
	if (!Adapter) { Adapter = MakeShared<FPlayerUILayerAdapter>(GetLocalPlayer()); }
	PruneInvalidLayers();
	if (Desc.bModal && Layers.ContainsByPredicate([](const FLayer& Layer) { return Layer.Desc.bModal; }))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("UI layer push rejected: modal owner=%s"), *Desc.Owner.ToString());
		return {};
	}
	if (!Layers.IsEmpty()) { Layers.Last().SavedFocus = Adapter->CaptureFocus(); }
	FTndaUILayerHandle Handle;
	Handle.Id = NextId++;
	Handle.Stack = this;
	Handle.Owner = Desc.Owner;
	Layers.Add({Desc, Handle});
	UpdateRootStates();
	ApplyTop();
	// 同幀可能再推入或彈出；弱堆疊與頂層身分共同阻止舊回呼搶回焦點。
	Adapter->NextTick([WeakThis = TWeakObjectPtr<UTndaUILayerStack>(this), Handle]()
	{
		UTndaUILayerStack* Stack = WeakThis.Get();
		if (!Stack || Stack->Layers.IsEmpty() || Stack->Layers.Last().Handle.Id != Handle.Id) { return; }
		if (TSharedPtr<SWidget> Saved = Stack->Layers.Last().SavedFocus.Pin()) { Stack->Adapter->RestoreFocus(Saved); }
		else if (UWidget* Target = Stack->Layers.Last().Desc.FocusTarget.Get()) { Stack->Adapter->Focus(Target); }
	});
	return Handle;
}

bool UTndaUILayerStack::Pop(FTndaUILayerHandle Handle)
{
	const int32 Index = Handle.Stack.Get() == this
		? Layers.IndexOfByPredicate([Handle](const FLayer& Layer) { return Layer.Handle.Id == Handle.Id; }) : INDEX_NONE;
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("UI layer pop ignored: invalid handle=%llu owner=%s stack=%s"),
			Handle.Id, *Handle.Owner.ToString(), *GetNameSafe(this));
		return false;
	}
	const bool bWasTop = Index == Layers.Num() - 1;
	RemoveLayerAt(Index);
	UpdateRootStates();
	if (bWasTop) { ApplyTop(); }
	return true;
}

FTndaUILayerHandle UTndaUILayerStack::ClearThenPush(const FTndaUILayerDesc& Desc)
{
	if (!Desc.FocusTarget.IsValid() || !Desc.RootWidget.IsValid())
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("UI layer clear ignored: invalid widget owner=%s"), *Desc.Owner.ToString());
		return {};
	}
	if (!Adapter) { Adapter = MakeShared<FPlayerUILayerAdapter>(GetLocalPlayer()); }
	while (!Layers.IsEmpty()) { RemoveLayerAt(Layers.Num() - 1); }
	// 先恢復舊根的原值，再讓新模態重新快照背景；不能把先前覆蓋的 false 當成原值。
	UpdateRootStates();
	return Push(Desc);
}

FTndaUILayerHandle UTndaUILayerStack::ShowMessage(TSubclassOf<USystemMessageBox> WidgetClass, const FText& Title,
	const FText& Message, TFunction<void()> Confirmed, FName Owner)
{
	if (!Adapter) { Adapter = MakeShared<FPlayerUILayerAdapter>(GetLocalPlayer()); }
	PruneInvalidLayers();
	if (!WidgetClass) { return {}; }
	if (Layers.ContainsByPredicate([](const FLayer& Layer) { return Layer.Desc.bModal; }))
	{
		UE_LOG(LogTndaFighter, Warning, TEXT("UI layer push rejected: modal owner=%s"), *Owner.ToString());
		return {};
	}
	USystemMessageBox* Widget = Adapter->CreateMessage(WidgetClass);
	if (!Widget) { return {}; }
	Widget->SetMessage(Title, Message);
	Widget->OnConfirmed.AddUniqueDynamic(this, &UTndaUILayerStack::HandleMessageConfirmed);
	if (!Widget->GetConfirmButton() || !Adapter->AddMessage(Widget))
	{
		Widget->OnConfirmed.RemoveDynamic(this, &UTndaUILayerStack::HandleMessageConfirmed);
		Adapter->RemoveMessage(Widget);
		return {};
	}
	const FTndaUILayerHandle Handle = Push({Widget->GetConfirmButton(), Widget, true, Owner, true});
	if (!Handle.IsValid())
	{
		Widget->OnConfirmed.RemoveDynamic(this, &UTndaUILayerStack::HandleMessageConfirmed);
		Adapter->RemoveMessage(Widget);
		return {};
	}
	OwnedMessage = Widget;
	OwnedMessageLayer = Handle;
	Layers.Last().Confirmed = MoveTemp(Confirmed);
	return Handle;
}

void UTndaUILayerStack::HandleMessageConfirmed(USystemMessageBox* Source)
{
	if (Layers.IsEmpty() || Layers.Last().Desc.RootWidget.Get() != Source || !Layers.Last().Handle.IsActive()) { return; }
	TFunction<void()> Confirmed = MoveTemp(Layers.Last().Confirmed);
	const FTndaUILayerHandle Handle = Layers.Last().Handle;
	Pop(Handle);
	// 舊層已失效、事件已解除且畫面已移除；行為可以重入 ShowMessage，不被舊清理刪除。
	if (Confirmed) { Confirmed(); }
}

void UTndaUILayerStack::RemoveLayerAt(int32 Index)
{
	if (Layers[Index].Handle.Id == OwnedMessageLayer.Id)
	{
		if (IsValid(OwnedMessage))
		{
			OwnedMessage->OnConfirmed.RemoveDynamic(this, &UTndaUILayerStack::HandleMessageConfirmed);
			Adapter->RemoveMessage(OwnedMessage);
		}
		OwnedMessage = nullptr;
		OwnedMessageLayer = {};
	}
	Layers.RemoveAt(Index);
}

void UTndaUILayerStack::PruneInvalidLayers()
{
	bool bRemoved = false;
	for (int32 Index = Layers.Num() - 1; Index >= 0; --Index)
	{
		if (Layers[Index].Desc.FocusTarget.IsValid() && Layers[Index].Desc.RootWidget.IsValid()) { continue; }
		UE_LOG(LogTndaFighter, Warning, TEXT("UI layer removed: invalid focus owner=%s"), *Layers[Index].Desc.Owner.ToString());
		RemoveLayerAt(Index);
		bRemoved = true;
	}
	if (bRemoved) { UpdateRootStates(); ApplyTop(); }
}

void UTndaUILayerStack::UpdateRootStates()
{
	TSet<TWeakObjectPtr<UWidget>> Covered;
	if (!Layers.IsEmpty())
	{
		UWidget* TopRoot = Layers.Last().Desc.RootWidget.Get();
		for (const FLayer& Layer : Layers)
		{
			if (Layer.Desc.RootWidget.IsValid() && Layer.Desc.RootWidget.Get() != TopRoot) { Covered.Add(Layer.Desc.RootWidget); }
		}
		if (Layers.Last().Desc.bModal)
		{
			for (UWidget* Root : Adapter->GetViewportRoots())
			{
				if (IsValid(Root) && Root != TopRoot) { Covered.Add(Root); }
			}
		}
	}
	for (auto It = DisabledRoots.CreateIterator(); It; ++It)
	{
		if (!Covered.Contains(It.Key()))
		{
			if (UWidget* Root = It.Key().Get()) { Adapter->SetRootEnabled(Root, It.Value()); }
			It.RemoveCurrent();
		}
	}
	for (const TWeakObjectPtr<UWidget>& Root : Covered)
	{
		if (!DisabledRoots.Contains(Root))
		{
			DisabledRoots.Add(Root, Adapter->IsRootEnabled(Root.Get()));
			Adapter->SetRootEnabled(Root.Get(), false);
		}
	}
}

void UTndaUILayerStack::ApplyTop()
{
	if (Layers.IsEmpty()) { Adapter->ApplyGame(); return; }
	const FTndaUILayerDesc& Desc = Layers.Last().Desc;
	if (UWidget* Target = Desc.FocusTarget.Get())
	{
		const TSharedPtr<SWidget> Saved = Layers.Last().SavedFocus.Pin();
		// UIOnly 的 Slate 操作可能稍後套用；不能先指定預設按鈕，再立即回焦到另一個快照目標。
		Adapter->ApplyUI(Saved.IsValid() ? Saved : Target->TakeWidget(), Desc.bShowMouseCursor);
		if (Saved.IsValid()) { Adapter->RestoreFocus(Saved); }
		else { Adapter->Focus(Target); }
	}
}
