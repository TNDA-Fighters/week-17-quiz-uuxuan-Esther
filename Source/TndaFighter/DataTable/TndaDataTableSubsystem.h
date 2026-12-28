// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TndaDataTableSubsystem.generated.h"

class UDataTable;
class UTndaDataTableReader;

/** 單張登記表的生命週期狀態；Failed 在下次通知前維持失敗，不反覆驗證或回退。 */
enum class ETndaTableState : uint8
{
	Unprepared,
	Ready,
	Failed
};

/** Subsystem 私有表格狀態的反射容器，讓原表與 Reader 的 UObject 參照受 GC 保護。 */
USTRUCT()
struct FTndaManagedTable
{
	GENERATED_BODY()

	/** GameInstance 只保存登記的軟路徑；首次查表前不載入戰鬥資產。 */
	TSoftObjectPtr<UDataTable> Asset;

	/** 首次查表才載入原表，直到明確釋放或 GameInstance 結束。 */
	UPROPERTY(Transient)
	TObjectPtr<UDataTable> Table = nullptr;

	/** 各表專用整理器與 Row 副本；變更通知只清除此物件中的整理結果。 */
	UPROPERTY(Transient)
	TObjectPtr<UTndaDataTableReader> Reader = nullptr;

	/** 原表的唯一訂閱；共用同一資產的其他 TableId 不再綁定，由持有 handle 的登記解除。 */
	FDelegateHandle ChangedHandle;

	/** 首次處理、有效命中與失敗的閘門。 */
	ETndaTableState State = ETndaTableState::Unprepared;

	/** 每次實際整表準備遞增，供 Log 追查是否不必要地重建快取。 */
	int32 PreparationCount = 0;
};

/** 每個 GameInstance 自動建立的表格管理；不依賴關卡角色，不使用跨實例可變快取。 */
UCLASS()
class TNDAFIGHTER_API UTndaDataTableSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** 只擷取 Project Settings 的登記，不於選單建立戰鬥表格或招式快取。 */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** 解除每張原表的通知並清除快取；世界換關卡不會另存角色或 AnimInstance。 */
	virtual void Deinitialize() override;

	/** 回傳已準備的唯讀 Reader；失效時整表重建，未登記或驗證失敗回傳 nullptr。 */
	const UTndaDataTableReader* FindPreparedTable(FName TableId);
	/** 返回選單或準備失敗時解除原表通知並釋放 Reader／表格；下一次查表可依同一登記重新準備。 */
	void ReleasePreparedTables();

	/** 根據 TableId 建立專用 Reader；一般表使用共用 Row 副本流程。Editor 的 Reimport 即時驗證以暫時 Outer 建立同型 Reader。 */
	static UTndaDataTableReader* CreateReader(FName TableId, UObject* Outer);

#if WITH_EDITOR
	/** 以可依 TableId 搜尋的固定格式把每筆錯誤與總數寫入 Output Log；PIE 停止流程與 Reimport 即時驗證共用。 */
	static void LogErrors(FName TableId, const FString& Source, const TArray<FString>& Errors);
#endif

private:

	/** DataTable 通知可能重複；使引用原表的登記失效，不在回呼中重建或影響當前攻擊。 */
	void InvalidateTable(UDataTable* ChangedTable);

		/** 對戰準備時交給 GameFlow 單次模態，確認後退出；其他 PIE 沿用原生摘要及延後停止，Reimport 不變。 */
	void ReportErrors(FName TableId, const FString& Source, const TArray<FString>& Errors);

#if WITH_EDITOR
	/**
	 * Command 或 Damage 剛準備完成時，若兩表皆 Ready 則檢查每招的 DamageId 存在於 Damage 表。
	 * 直接讀取登記狀態而不遞迴查找；失敗時只將 Command 標為 Failed 並列錯，Damage 仍可查詢。
	 */
	void ValidateCrossTableReferences(FName PreparedTableId);
#endif

	/** 初始化時固定的登記快照；所有 UObject 透過此容器被 GC 追蹤。 */
	UPROPERTY(Transient)
	TMap<FName, FTndaManagedTable> ManagedTables;

	/** 清理後拒絕新查找，避免其他 Subsystem 結束順序造成重新載入。 */
	bool bInitialized = false;

	/** 同一 GameInstance 的錯誤對話框與停止請求最多一次；其他錯表仍完整列錯。 */
	bool bEndPlayRequested = false;
};
