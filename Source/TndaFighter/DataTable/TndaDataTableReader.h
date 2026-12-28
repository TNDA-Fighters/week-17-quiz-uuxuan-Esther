// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Object.h"
#include "TndaDataTableReader.generated.h"

class UDataTable;

/** 單表整理器；由 Subsystem 持有，Row 為獨立副本，禁止保存角色或原表 Row 指標。 */
UCLASS()
class TNDAFIGHTER_API UTndaDataTableReader : public UObject
{
	GENERATED_BODY()

public:
	/** 首次讀取或失效後走訪整表；專用 Reader 可追加整理與 Editor 驗證，錯誤交由管理者彙整。 */
	virtual bool Prepare(const UDataTable* Table, TArray<FString>& OutErrors);

	/** 通知／結束時釋放整理結果；不讀表、不執行驗證，也不改寫呼叫者已有副本。 */
	virtual void Reset();

	/** 取得可獨立持有的 Row 副本；失敗清空輸出，呼叫端須以 UPROPERTY 保護長期持有的 UObject。 */
	bool TryGetRowCopy(FName RowName, FInstancedStruct& OutRow) const;

protected:
	/** 反射結構同時追蹤 Row 中 UObject，避免 Reimport 或 GC 使快取參照失效。 */
	UPROPERTY(Transient)
	TMap<FName, FInstancedStruct> Rows;
};
