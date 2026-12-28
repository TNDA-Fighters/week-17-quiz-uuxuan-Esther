// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPtr.h"

#if WITH_EDITOR

class UDataTable;

/**
 * Editor 常駐的 Reimport 即時驗證：登記表 Reimport 完成後立刻以正式讀表流程整表驗證並提示，不等 PIE。
 * 只列錯與提示，不改變任何 GameInstance 的表格狀態；PIE 中的失效重建與停止 PIE 仍由 Subsystem 負責。
 */
namespace TndaDataTableEditorValidation
{
	/** 模組啟動時訂閱 Reimport 完成通知；重複呼叫只訂閱一次。 */
	void Register();

	/** 模組關閉時解除訂閱。 */
	void Unregister();

	/**
	 * 以暫時 Reader 準備每張登記表，並在 Command 與 Damage 都準備成功時做跨表檢查。
	 * OutErrors 依 TableId 收集錯誤，全部通過時為空並回傳 true；不寫 Log、不顯示對話框，供 Reimport 回呼與測試共用。
	 */
	bool ValidateTables(const TMap<FName, TSoftObjectPtr<UDataTable>>& Tables, TMap<FName, TArray<FString>>& OutErrors);
}

#endif
