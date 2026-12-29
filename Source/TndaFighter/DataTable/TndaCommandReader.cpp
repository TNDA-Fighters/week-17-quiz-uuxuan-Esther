// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaCommandReader.h"
#include "Animation/AnimMontage.h"
#include "DataTable/TndaDamageReader.h"
#include "DataTable/TndaDataTableSubsystem.h"
#include "Engine/GameInstance.h"
#include "TndaFighter.h"
#include "DataTable/TndaCommandValidation.h"

bool UTndaCommandReader::Prepare(const UDataTable* Table, TArray<FString>& OutErrors)
{
	// 1. 共用 Prepare 先透過虛擬 Reset 清掉舊 Commands／Rows，再複製原表；失敗時也不回退舊版本。
	const bool bCopied = Super::Prepare(Table, OutErrors);
#if WITH_EDITOR
	// 匯入後的 RowMap 可能已遺失重複 ID 或非法數字的原文，Editor 必須另外檢查來源 CSV。
	TndaCommandValidation::ValidateSource(Table, OutErrors);
#endif
	// 2. 在 Get<FTndaCommandRow>() 前確認完全相符的 RowStruct，避免把其他表格的記憶體當作 Command。
	if (!IsValid(Table) || Table->GetRowStruct() != FTndaCommandRow::StaticStruct())
	{
#if WITH_EDITOR
		OutErrors.Add(TEXT("Row=* Field=RowStruct: Command 必須使用 TndaCommandRow。"));
#endif
		return false;
	}
	// 3. 走訪全部 Row，先整理成角色可直接使用的副本；即使某列有錯，也繼續蒐集後續列的問題。
	bool bAllPrepared = bCopied;
	for (const auto& Pair : Rows)
	{
		const FTndaCommandRow& Row = Pair.Value.Get<FTndaCommandRow>();
		FTndaCommand Command;
		// ID 已被 UE 匯入器用作 Row Name，需從 Map 的 key 還原成數值，才能讓 2 排在 10 前面。
		const bool bIdValid = TndaCommandData::ParseInteger(Pair.Key.ToString(), Command.Id, true);
		const bool bKeysValid = TndaCommandData::ParseKeys(Row.Keys, Command.Attack, Command.Direction, Command.Keys);
		const bool bShortNameValid = TndaCommandData::IsMontageShortName(Row.Montage);
		if (bShortNameValid)
		{
			// 固定在約定目錄解析 Package.Asset 路徑，不搜尋同名替代品；這裡的字串不會建立 cook 引用，
			// 部署仍依 DefaultGame.ini 收錄動畫目錄。載入集中於整表準備，正常選招不重複載入。
			const FString Path = FString::Printf(TEXT("/Game/Fighting/Anims/%s.%s"), *Row.Montage, *Row.Montage);
			Command.Montage = LoadObject<UAnimMontage>(nullptr, *Path);
		}
		Command.Title = Row.Title;
		Command.PlayRate = Row.PlayRate;
		Command.Priority = Row.Priority;
		Command.CameraShot = Row.CameraShot;
		// Damage 只快照 ID；是否存在於 Damage 表由 Editor 跨表檢查與命中當下的查表決定，這裡不載入 Damage 表。
		Command.DamageId = Row.Damage;
		// Hitbox 與 Hurtboxes 同時留空是無傷害招式的唯一寫法；只留空其中一欄仍依原規則報錯，不猜作者意圖。
		// Damage 是 int 欄，原生匯入把空白轉成 0，打包版無法分辨留空與 0，因此不以它判斷種類（Editor 另查原文）。
		Command.bNoDamage = Row.Hitbox.TrimStartAndEnd().IsEmpty() && Row.Hurtboxes.TrimStartAndEnd().IsEmpty();
		// 判定部位是命中流程的必要資料，非 Editor 也必須通過 token 檢查，否則該招無法安全開啟 Hitbox。
		const bool bHitboxValid = Command.bNoDamage || TndaCommandData::ParseHitbox(Row.Hitbox, Command.Hitbox);
		const bool bHurtboxesValid = Command.bNoDamage || TndaCommandData::ParseHurtboxes(Row.Hurtboxes, Command.Hurtboxes);
		// 無傷害招式也可填 Link（ADR-0009）；列與 Montage 的 Link 標記是否一致由 ValidateTiming 檢查。
		const bool bLinkValid = TndaCommandData::ParseLinks(Row.Link, Command.Link);
		// 起手資格決定待機時會不會選到連段步驟；非法文字若默默視為可起手，第二段就可能從待機直接出招。
		const bool bOpenerValid = TndaCommandData::ParseOpener(Row.Opener, Command.bOpener);
		// 收招轉向同樣不能把錯字默默當成關閉，否則作者以為設定了卻看不到效果。
		const bool bFaceValid = TndaCommandData::ParseFaceOpponentOnEnd(Row.FaceOpponentOnEnd, Command.bFaceOpponentOnEnd);
		// 非 Editor 仍需確保整理與播放必備資料有效；Title、CSV 原文及 Montage 結構等詳細檢查只在 Editor 執行。
		const bool bRateValid = FMath::IsFinite(Row.PlayRate) && Row.PlayRate > 0.0f;
		const bool bRowValid = bIdValid && bKeysValid && IsValid(Command.Montage) && bRateValid && bHitboxValid && bHurtboxesValid && bLinkValid && bOpenerValid && bFaceValid;
		bAllPrepared &= bRowValid;
		if (!bLinkValid)
		{
			OutErrors.Add(FString::Printf(TEXT("Row=%s Field=Link: 必須是無重複、無空 token 的標準 int32 ID 清單，或空整欄。"), *Pair.Key.ToString()));
		}
		if (!bOpenerValid) { OutErrors.Add(FString::Printf(TEXT("Row=%s Field=Opener: 只接受空白、TRUE 或 FALSE（區分大小寫）。"), *Pair.Key.ToString())); }
		if (!bFaceValid) { OutErrors.Add(FString::Printf(TEXT("Row=%s Field=FaceOpponentOnEnd: 只接受空白、TRUE 或 FALSE（區分大小寫）。"), *Pair.Key.ToString())); }
#if !WITH_EDITOR
		// 打包版也需拒絕無法安全推導傷害與接招邊界的 Montage。
		if (Command.Montage) { bAllPrepared &= TndaCommandValidation::ValidateTiming(Command.Montage, Pair.Key, Command.bNoDamage, !Command.Link.IsEmpty(), OutErrors); }
		// 打包版沒有 Editor 的完整驗證與對話框，仍要能從 Log 看出整表失敗出在哪一列的哪個檢查。
		if (!bRowValid)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("DataTables TableId=Command Row=%s invalid: id=%d keys=%d montage=%d rate=%d hitbox=%d hurtboxes=%d (Hitbox='%s' Hurtboxes='%s' Montage='%s')"),
				*Pair.Key.ToString(), bIdValid, bKeysValid, IsValid(Command.Montage), bRateValid, bHitboxValid, bHurtboxesValid, *Row.Hitbox, *Row.Hurtboxes, *Row.Montage);
		}
#endif
#if WITH_EDITOR
		const auto Error = [&OutErrors, &Pair](const TCHAR* Field, const TCHAR* Reason)
		{
			OutErrors.Add(FString::Printf(TEXT("Row=%s Field=%s: %s"), *Pair.Key.ToString(), Field, Reason));
		};
		if (!bIdValid) { Error(TEXT("ID"), TEXT("必須是無多餘前置零的 int32 十進位整數。")); }
		if (Row.Title.TrimStartAndEnd().IsEmpty()) { Error(TEXT("Title"), TEXT("顯示名稱不可空白。")); }
		if (!bKeysValid) { Error(TEXT("Keys"), TEXT("只接受 X／Y，或一個 4／6／8／2 方向加一個攻擊。")); }
		if (!bShortNameValid) { Error(TEXT("Montage"), TEXT("必須填英數／底線短名，不可包含完整路徑。")); }
		else if (!Command.Montage) { Error(TEXT("Montage"), TEXT("指定目錄內不存在此 AnimMontage，或資產類型不符。")); }
		if (!bRateValid) { Error(TEXT("PlayRate"), TEXT("必須是有限且大於零的數值。")); }
		const UEnum* CameraShotEnum = StaticEnum<ECombatCameraShot>();
		const int32 CameraShotIndex = CameraShotEnum
			? CameraShotEnum->GetIndexByValue(static_cast<int64>(Row.CameraShot))
			: INDEX_NONE;
		if (CameraShotIndex == INDEX_NONE
			|| static_cast<int64>(Row.CameraShot) == CameraShotEnum->GetMaxEnumValue()
			|| CameraShotEnum->HasMetaData(TEXT("Hidden"), CameraShotIndex))
		{
			Error(TEXT("CameraShot"), TEXT("必須是 ECombatCameraShot 的有效值。"));
		}
		if (!bHitboxValid) { Error(TEXT("Hitbox"), TEXT("必須是 hand_r／hand_l／foot_r 之一。")); }
		if (!bHurtboxesValid) { Error(TEXT("Hurtboxes"), TEXT("必須是 head／pelvis／calf_l／calf_r 的非空、無重複逗號清單。")); }
		if (Command.Montage) { TndaCommandValidation::ValidateMontage(Command.Montage, Pair.Key, Command.bNoDamage, !Command.Link.IsEmpty(), OutErrors); }
#endif
		// Commands 是帶 UPROPERTY 的容器，保存資料副本及可追蹤的 Montage 參照；此時尚未對外發佈。
		Commands.Add(MoveTemp(Command));
	}
	TndaCommandValidation::ValidateLinks(Commands, OutErrors);
	// 4. 任一整理失敗或驗證錯誤都使整表失敗；Subsystem 會 Reset，阻止呼叫端取得部分成功的候選。
	if (!bAllPrepared || !OutErrors.IsEmpty())
	{
		return false;
	}
	// 5. 依 Priority 降冪、同值有方向者優先、最後數值 ID 升冪固定整表排序。
	// 查詢只找第一個符合者；高 Priority 單鍵仍能勝過低 Priority 組合，不依 RowMap 或 CSV 列序決定勝負。
	Commands.Sort([](const FTndaCommand& A, const FTndaCommand& B)
	{
		if (A.Priority != B.Priority) { return A.Priority > B.Priority; }
		if ((A.Direction != 0) != (B.Direction != 0)) { return A.Direction != 0; }
		return A.Id < B.Id;
	});
	return true;
}

bool UTndaCommandReader::TrySelectLinkedCommand(UGameInstance* GameInstance, FName Attack, const TArray<int32>& Directions, const TArray<int32>& Link, FTndaCommand& OutCommand)
{
	return SelectCommand(GameInstance, Attack, Directions, &Link, OutCommand);
}

bool UTndaCommandReader::TrySelectCommand(UGameInstance* GameInstance, FName Attack, const TArray<int32>& Directions, FTndaCommand& OutCommand)
{
	return SelectCommand(GameInstance, Attack, Directions, nullptr, OutCommand);
}

bool UTndaCommandReader::GetCommandCandidates(UGameInstance* GameInstance, TArray<FTndaCommand>& OutCandidates, const TArray<int32>* Link)
{
	OutCandidates.Reset();
	UTndaDataTableSubsystem* Tables = IsValid(GameInstance) ? GameInstance->GetSubsystem<UTndaDataTableSubsystem>() : nullptr;
	const UTndaCommandReader* Reader = Tables ? Cast<UTndaCommandReader>(Tables->FindPreparedTable(TEXT("Command"))) : nullptr;
	if (!Reader) { return false; }
	// 查詢過程只使用值副本；不讓 AI 持有失效／重新準備後的 Reader 元素指標。
	const TArray<FTndaCommand> PreparedCommands = Reader->Commands;
	for (const FTndaCommand& Candidate : PreparedCommands)
	{
		if (Link && !Link->Contains(Candidate.Id)) { continue; }
		const TArray<int32> Directions = Candidate.Direction == 0 ? TArray<int32>{} : TArray<int32>{Candidate.Direction};
		FTndaCommand Selected;
		if (SelectCommand(GameInstance, Candidate.Attack, Directions, Link, Selected) && Selected.Id == Candidate.Id)
		{
			// 原表 ID 唯一，逐列最多加入一次，不因可對應的其他方向組合而增加權重。
			OutCandidates.Add(MoveTemp(Selected));
		}
	}
	return true;
}

bool UTndaCommandReader::SelectCommand(UGameInstance* GameInstance, FName Attack, const TArray<int32>& Directions, const TArray<int32>* Link, FTndaCommand& OutCommand)
{
	// 1. 每次都從呼叫者所屬 GameInstance 的管理入口查找，讓 Reimport 失效後有機會重建；
	// 找不到管理者、表格或專用 Reader 時，輸出維持空結果，不沿用呼叫端上一次選中的招式。
	OutCommand = FTndaCommand();
	UTndaDataTableSubsystem* Tables = IsValid(GameInstance) ? GameInstance->GetSubsystem<UTndaDataTableSubsystem>() : nullptr;
	const UTndaCommandReader* Reader = Tables ? Cast<UTndaCommandReader>(Tables->FindPreparedTable(TEXT("Command"))) : nullptr;
	if (!Reader)
	{
		return false;
	}
	// 2. 候選已按勝出規則排序；Direction=0 不附加方向條件，其餘只需出現在本次方向集合內。
	// 斜向可同時符合兩列單方向組合，由既有排序選出第一列；無匹配時不任選一招。
	for (const FTndaCommand& Candidate : Reader->Commands)
	{
		// 先排除集合外的候選，不能讓全表優先度較高的招式攔截合法 Link；空集合自然沒有結果。
		if (Link && !Link->Contains(Candidate.Id)) { continue; }
		// 一般起手只看有起手資格的招式；接招時 Link 已明確列出合法步驟，不再看起手資格。
		if (!Link && !Candidate.bOpener) { continue; }
		if (Candidate.Attack == Attack && (Candidate.Direction == 0 || Directions.Contains(Candidate.Direction)))
		{
			// 3. 回傳值副本，不讓角色持有容器內元素的指標；快取重建後，當前攻擊仍保留原資料。
			OutCommand = Candidate;
			return true;
		}
	}
	return false;
}

#if WITH_EDITOR
void UTndaCommandReader::ValidateDamageReferences(const UTndaDamageReader& DamageReader, TArray<FString>& OutErrors) const
{
	// 逐招檢查而不在第一筆錯誤停止，讓一次回報列出所有指向不存在 Damage ID 的招式；錯誤格式沿用單表驗證。
	for (const FTndaCommand& Command : Commands)
	{
		// 無傷害招式不參照 Damage 表；其 DamageId 只是空白欄位的匯入預設值。
		if (!Command.bNoDamage && !DamageReader.ContainsDamageId(Command.DamageId))
		{
			OutErrors.Add(FString::Printf(TEXT("Row=%d Field=Damage: Damage 表沒有 ID %d。"), Command.Id, Command.DamageId));
		}
	}
}
#endif

void UTndaCommandReader::Reset()
{
	// 專用整理結果與原始 Row 副本必須一起失效；這只釋放 Reader 自己的參照，不停止已開始的播放。
	Commands.Reset();
	Super::Reset();
}
