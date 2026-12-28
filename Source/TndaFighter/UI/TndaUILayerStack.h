// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "TndaUILayerStack.generated.h"

class UWidget;
class SWidget;
class UTndaUILayerStack;
class ITndaUILayerAdapter;
class USystemMessageBox;
struct FTndaUILayerStackTestAccess;

/** 推入成功的憑證；預設值無效，只能交回原堆疊彈出，不持有畫面物件。 */
struct TNDAFIGHTER_API FTndaUILayerHandle
{
	/** 原堆疊仍保有本層才有效；彈出、清空與剔除後立即失效。 */
	bool IsValid() const;
	/** 只有仍存活的頂層可接收按鈕意圖；被模態覆蓋時為 false。 */
	bool IsActive() const;
private:
	friend class UTndaUILayerStack;
	/** 同一堆疊內永不重用的序號，零表示未推入。 */
	uint64 Id = 0;
	/** 避免另一位本機玩家的相同序號誤刪本層。 */
	TWeakObjectPtr<UTndaUILayerStack> Stack;
	/** 即使已彈出仍保留診斷來源，讓重複清理的 Warning 可追查擁有者。 */
	FName Owner;
};

/** 擁有者已建立的介面層；堆疊只借用 Widget，不改變可見性或 viewport 成員資格。 */
struct FTndaUILayerDesc
{
	/** 預設鍵盤焦點；推入時必須有效。 */
	TWeakObjectPtr<UWidget> FocusTarget;
	/** 本層的畫面根；由擁有者保活與移除。 */
	TWeakObjectPtr<UWidget> RootWidget;
	/** 本層取得輸入時是否顯示游標。 */
	bool bShowMouseCursor = true;
	/** 診斷用來源名稱，無效操作會連同 handle 記錄。 */
	FName Owner;
	/** 暫停與訊息等模態層互斥；一般選單與結算層為 false。 */
	bool bModal = false;
};

/** 本機玩家的介面輸入生命週期；跨 World 存活，擁有者須在 EndPlay 顯式彈出。 */
UCLASS()
class TNDAFIGHTER_API UTndaUILayerStack : public ULocalPlayerSubsystem
{
	GENERATED_BODY()
public:
	/** 借用已顯示的 Widget，立即與下一 Tick 設焦點；無效描述或第二個模態回傳空憑證；剔除焦點已失效的舊層並記 Warning。 */
	FTndaUILayerHandle Push(const FTndaUILayerDesc& Desc);
	/** 移除指定層；無效憑證記 Warning 並回傳 false，空堆疊回遊戲 viewport。 */
	bool Pop(FTndaUILayerHandle Handle);
	/** 致命層取代全部操作層；描述無效時保持原狀，成功後舊憑證全失效並清理自建訊息，不改 World 暫停。 */
	FTndaUILayerHandle ClearThenPush(const FTndaUILayerDesc& Desc);
	/** 建立並顯示單確認模態；拒絕時回空憑證，確認先彈出與移除畫面再執行一次行為。類別與音效由呼叫者提供。 */
	FTndaUILayerHandle ShowMessage(TSubclassOf<USystemMessageBox> WidgetClass, const FText& Title, const FText& Message,
		TFunction<void()> Confirmed, FName Owner);
private:
	friend struct FTndaUILayerStackTestAccess;
	friend struct FTndaUILayerHandle;
	/** 堆疊紀錄只保留弱 Widget 與憑證，不延長舊 World 的壽命。 */
	struct FLayer
	{
		/** 原始描述，回到本層時重新套用輸入狀態。 */
		FTndaUILayerDesc Desc;
		/** 本次推入身分；移除後不重用。 */
		FTndaUILayerHandle Handle;
		/** 被上層遮蔽前的實際 Slate 焦點；失效才回宣告目標，不保活畫面。 */
		TWeakPtr<SWidget> SavedFocus;
		/** 只有 ShowMessage 建立的層才持有確認行為；移除層即捨棄，確認時先移出再清理。 */
		TFunction<void()> Confirmed;
	};
	/** 由底至頂的有效層。 */
	TArray<FLayer> Layers;
	/** 唯一由堆疊建立的訊息框；需保活到彈出，外部建立的畫面仍只借用。 */
	UPROPERTY(Transient)
	TObjectPtr<USystemMessageBox> OwnedMessage;
	/** 用層身分清理自建訊息，即使其根或焦點的弱參照已失效也不能遺留事件。 */
	FTndaUILayerHandle OwnedMessageLayer;
	/** 被本堆疊停用的根及其原值；弱參照不延長舊 World 壽命。 */
	TMap<TWeakObjectPtr<UWidget>, bool> DisabledRoots;
	/** 下一個可發出的憑證序號。 */
	uint64 NextId = 1;
	/** 套用當前最上層；沒有層時將輸入歸還遊戲。 */
	void ApplyTop();
	/** 重算仍受覆蓋的根；非頂層先結束時不能提早重新啟用其他被覆蓋畫面。 */
	void UpdateRootStates();
	/** 剔除失效畫面並清理堆疊自建訊息；不讓舊 World 持有模態資格。 */
	void PruneInvalidLayers();
	/** 解除自建訊息事件並移出 viewport，再移除層；不執行確認行為或設定焦點。 */
	void RemoveLayerAt(int32 Index);
	/** 只接收仍位於頂層的訊息身分；先彈出與清理，再執行已移出的行為。 */
	UFUNCTION()
	void HandleMessageConfirmed(USystemMessageBox* Source);
	/** 僅內部測試裝配可替換的平台操作；不屬擁有者 API。 */
	TSharedPtr<ITndaUILayerAdapter> Adapter;
};
