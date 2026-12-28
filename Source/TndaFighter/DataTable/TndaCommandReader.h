// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaDataTableReader.h"
#include "TndaCommandReader.generated.h"

class UGameInstance;
class UTndaDamageReader;

/** Command 表專用整理器，將 Keys／Montage 短名／Damage ID／判定部位／Link 整理成角色可直接使用的資料。 */
UCLASS()
class TNDAFIGHTER_API UTndaCommandReader : public UTndaDataTableReader
{
	GENERATED_BODY()

public:
	/** 玩家／CPU 共用的一般起手入口；只選有起手資格的招式，僅讀所屬 GI 的已準備資料，輸出獨立副本，失敗時清空結果。 */
	static bool TrySelectCommand(UGameInstance* GameInstance, FName Attack, const TArray<int32>& Directions, FTndaCommand& OutCommand);

	/** 逐列用 Attack 與最小方向經相同 selector 選回自身；每個可選 ID 恰一份值副本，供 CPU 等權抽選。
	 * Link=nullptr 為一般起手，只含有起手資格的招式；有提供集合時先限於其中的 ID 且不看起手資格，空集合沒有候選，集合外優先度不能攔截。
	 * 每次經所屬 GameInstance 重新取得有效 Reader；整表失敗回傳 false 並清空，不沿用舊候選。
	 */
	static bool GetCommandCandidates(UGameInstance* GameInstance, TArray<FTndaCommand>& OutCandidates, const TArray<int32>* Link = nullptr);

	/** 先限定起招快照的 Link 候選，再套用一般選招排序；不看起手資格，空候選必定失敗，結果為最新表格的獨立副本。 */
	static bool TrySelectLinkedCommand(UGameInstance* GameInstance, FName Attack, const TArray<int32>& Directions, const TArray<int32>& Link, FTndaCommand& OutCommand);

	/** 走訪全部 Row，Editor 同時檢查正式 CSV 與每份 Montage；任一錯誤不發佈部分快取。 */
	virtual bool Prepare(const UDataTable* Table, TArray<FString>& OutErrors) override;

#if WITH_EDITOR
	/** 跨表檢查：每招的 DamageId 必須存在於已準備的 Damage 表；只追加錯誤，由 Subsystem 決定是否標記失敗。 */
	void ValidateDamageReferences(const UTndaDamageReader& DamageReader, TArray<FString>& OutErrors) const;
#endif

	/** 清除 Row 副本及整理後招式強參照；不修改呼叫者副本或正在播放的 instance。 */
	virtual void Reset() override;

private:
	/** 共用排序後的查詢；Link=nullptr 表示一般起手並略過沒有起手資格的招式，非空指標（含空集合）則嚴格限制候選。 */
	static bool SelectCommand(UGameInstance* GameInstance, FName Attack, const TArray<int32>& Directions, const TArray<int32>* Link, FTndaCommand& OutCommand);

	/** 所有已整理招式；有效版本才由管理者提供查詢，Montage 隨容器受 GC 保護。 */
	UPROPERTY(Transient)
	TArray<FTndaCommand> Commands;
};
