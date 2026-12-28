// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaDamageReader.h"
#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaDataTableSubsystem.h"
#include "Engine/GameInstance.h"
#include "TndaFighter.h"
#if WITH_EDITOR
#include "DataTable/TndaDataTableValidation.h"
#endif

bool UTndaDamageReader::Prepare(const UDataTable* Table, TArray<FString>& OutErrors)
{
	// 1. 共用 Prepare 先透過虛擬 Reset 清掉舊 Damages／Rows，再複製原表；失敗時也不回退舊版本。
	const bool bCopied = Super::Prepare(Table, OutErrors);
#if WITH_EDITOR
	// 匯入後的 RowMap 可能已遺失重複 ID 或非法數字的原文，Editor 必須另外檢查來源 CSV。
	// 五欄契約固定為 ID,Title,Damage,Hitstun,Blockstun；三個數值原文都必須完整解析為 int32 且不為負，
	// 舊三欄 CSV 因表頭欄數不符而擋下，硬直不能靜默補 0。
	TndaDataTableValidation::ValidateCsvSource(Table, { TEXT("ID"), TEXT("Title"), TEXT("Damage"), TEXT("Hitstun"), TEXT("Blockstun") },
		[](const TArray<const TCHAR*>& Cells, const TFunctionRef<void(const TCHAR*, const FString&)>& Error)
		{
			const TCHAR* Fields[] = { TEXT("Damage"), TEXT("Hitstun"), TEXT("Blockstun") };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Fields); ++Index)
			{
				int32 Value = 0;
				if (!TndaCommandData::ParseInteger(Cells[2 + Index], Value, false) || Value < 0)
				{
					Error(Fields[Index], TEXT("原始內容必須完整解析為大於等於 0 的 int32。"));
				}
			}
		}, OutErrors);
#endif
	// 2. 在 Get<FTndaDamageRow>() 前確認完全相符的 RowStruct，避免把其他表格的記憶體當作 Damage。
	if (!IsValid(Table) || Table->GetRowStruct() != FTndaDamageRow::StaticStruct())
	{
#if WITH_EDITOR
		OutErrors.Add(TEXT("Row=* Field=RowStruct: Damage 必須使用 TndaDamageRow。"));
#endif
		return false;
	}
	// 3. 走訪全部 Row 整理成以數值 ID 為鍵的副本；即使某列有錯，也繼續蒐集後續列的問題。
	bool bAllPrepared = bCopied;
	for (const auto& Pair : Rows)
	{
		const FTndaDamageRow& Row = Pair.Value.Get<FTndaDamageRow>();
		FTndaDamage Damage;
		// ID 已被 UE 匯入器用作 Row Name，需從 Map 的 key 還原成數值，才能與 Command 的 Damage 欄整數比對。
		const bool bIdValid = TndaCommandData::ParseInteger(Pair.Key.ToString(), Damage.Id, true);
		Damage.Title = Row.Title;
		Damage.Damage = Row.Damage;
		Damage.Hitstun = Row.Hitstun;
		Damage.Blockstun = Row.Blockstun;
		// 非 Editor 仍需確保 ID 可解析且扣血量與兩個硬直都不為負；Title 與 CSV 原文檢查只在 Editor 執行。
		const bool bDamageValid = Row.Damage >= 0;
		const bool bHitstunValid = Row.Hitstun >= 0;
		const bool bBlockstunValid = Row.Blockstun >= 0;
		bAllPrepared &= bIdValid && bDamageValid && bHitstunValid && bBlockstunValid;
#if !WITH_EDITOR
		// 打包版沒有 Editor 驗證，整表失敗時至少記錄失敗列與檢查結果。
		if (!(bIdValid && bDamageValid && bHitstunValid && bBlockstunValid))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("DataTables TableId=Damage Row=%s invalid: id=%d damage=%d hitstun=%d blockstun=%d"),
				*Pair.Key.ToString(), bIdValid, bDamageValid, bHitstunValid, bBlockstunValid);
		}
#endif
#if WITH_EDITOR
		const auto Error = [&OutErrors, &Pair](const TCHAR* Field, const TCHAR* Reason)
		{
			OutErrors.Add(FString::Printf(TEXT("Row=%s Field=%s: %s"), *Pair.Key.ToString(), Field, Reason));
		};
		if (!bIdValid) { Error(TEXT("ID"), TEXT("必須是無多餘前置零的 int32 十進位整數。")); }
		if (Row.Title.TrimStartAndEnd().IsEmpty()) { Error(TEXT("Title"), TEXT("顯示名稱不可空白。")); }
		if (!bDamageValid) { Error(TEXT("Damage"), TEXT("扣血量必須大於等於 0。")); }
		if (!bHitstunValid) { Error(TEXT("Hitstun"), TEXT("受擊硬直設計幀必須大於等於 0。")); }
		if (!bBlockstunValid) { Error(TEXT("Blockstun"), TEXT("防禦硬直設計幀必須大於等於 0。")); }
#endif
		if (bIdValid)
		{
			Damages.Add(Damage.Id, MoveTemp(Damage));
		}
	}
	// 4. 任一整理失敗或驗證錯誤都使整表失敗；Subsystem 會 Reset，阻止呼叫端取得部分成功的資料。
	return bAllPrepared && OutErrors.IsEmpty();
}

bool UTndaDamageReader::TryGetDamage(UGameInstance* GameInstance, int32 DamageId, FTndaDamage& OutDamage)
{
	// 每次都從呼叫者所屬 GameInstance 的管理入口查找，讓 Reimport 失效後的下一次命中取得新值；
	// 找不到管理者、表格、專用 Reader 或指定 ID 時，輸出維持空結果，不沿用呼叫端上一次的傷害值。
	OutDamage = FTndaDamage();
	UTndaDataTableSubsystem* Tables = IsValid(GameInstance) ? GameInstance->GetSubsystem<UTndaDataTableSubsystem>() : nullptr;
	const UTndaDamageReader* Reader = Tables ? Cast<UTndaDamageReader>(Tables->FindPreparedTable(TEXT("Damage"))) : nullptr;
	const FTndaDamage* Found = Reader ? Reader->Damages.Find(DamageId) : nullptr;
	if (!Found)
	{
		return false;
	}
	// 回傳值副本，不讓角色持有容器內元素的指標；快取重建後，呼叫端已取得的值不受影響。
	OutDamage = *Found;
	return true;
}

void UTndaDamageReader::Reset()
{
	// 專用整理結果與原始 Row 副本必須一起失效；這只釋放 Reader 自己的資料，不影響已扣除的生命值。
	Damages.Reset();
	Super::Reset();
}
