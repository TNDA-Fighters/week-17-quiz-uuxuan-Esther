// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaCommandValidation.h"
#include "DataTable/TndaCommandData.h"
#include "Animation/AnimMontage.h"
#include "Fighting/FightingCommandLink.h"
#include "TndaFighter.h"

bool TndaCommandValidation::ValidateTiming(const UAnimMontage* Montage, FName RowName, bool bNoDamage, bool bRowHasLink, TArray<FString>& OutErrors)
{
	FFightingAttackTiming Timing;
	TArray<FString> Errors;
	const bool bValid = FFightingAttackTiming::ReadMontage(Montage, Timing, Errors);
	for (const FString& Error : Errors)
	{
		OutErrors.Add(FString::Printf(TEXT("Row=%s Montage=%s %s"), *RowName.ToString(), *GetPathNameSafe(Montage), *Error));
	}
	// 列說不打人卻給了 Damage Notify（或反之）時，執行期會用錯的階段規則；Montage 自身合法也要拒絕。
	if (bValid && Timing.IsNoDamage() != bNoDamage)
	{
		OutErrors.Add(FString::Printf(TEXT("Row=%s Montage=%s Field=Notify: %s"), *RowName.ToString(), *GetPathNameSafe(Montage),
			bNoDamage ? TEXT("無傷害招式的 Montage 不得含 Damage Notify（可帶三種 Link Notify 以在落地後接招）。")
				: TEXT("有傷害招式的 Montage 不得含 Airborne Arc；需要離地請把 Hitbox、Damage、Hurtboxes 一起留空。")));
		return false;
	}
	// 無傷害招式的列 Link 與 Montage 的 Link 標記是同一件事的兩面：只填其中一邊，不是永遠接不到就是窗口沒有候選。
	if (bValid && bNoDamage && Timing.HasLinkMarkers() != bRowHasLink)
	{
		OutErrors.Add(FString::Printf(TEXT("Row=%s Montage=%s Field=Link: %s"), *RowName.ToString(), *GetPathNameSafe(Montage),
			bRowHasLink ? TEXT("無傷害招式填了 Link，Montage 必須各有一個 CommandLink Preorder／Enable／Disable Notify。")
				: TEXT("Montage 帶 CommandLink Notify，無傷害招式的 Link 不得留空。")));
		return false;
	}
	return bValid;
}

void TndaCommandValidation::ValidateLinks(TConstArrayView<FTndaCommand> Commands, TArray<FString>& OutErrors)
{
	TMap<int32, int32> IndexById;
	TArray<int32> Incoming;
	Incoming.Init(0, Commands.Num());
	// Incoming 會在拓樸消去時遞減歸零，另存「是否曾被合法 Link 指向」供孤立步驟警告使用。
	TArray<bool> HasIncoming;
	HasIncoming.Init(false, Commands.Num());
	for (int32 Index = 0; Index < Commands.Num(); ++Index) { IndexById.Add(Commands[Index].Id, Index); }
	for (const FTndaCommand& Command : Commands)
	{
		for (const int32 Id : Command.Link)
		{
			const int32* Target = IndexById.Find(Id);
			if (!Target)
			{
				OutErrors.Add(FString::Printf(TEXT("Row=%d Field=Link: 找不到後續 ID %d。"), Command.Id, Id));
				continue;
			}
			++Incoming[*Target];
			HasIncoming[*Target] = true;
			// 無傷害招式只能起手：它可以往外接（ADR-0009），但被接入後的交接時序（離地中被交接進來）未經設計與驗收。
			if (Commands[*Target].bNoDamage)
			{
				OutErrors.Add(FString::Printf(TEXT("Row=%d Field=Link: 後續 ID %d 是無傷害招式，只能起手，不能被接入。"), Command.Id, Id));
			}
			if (Id == Command.Id)
			{
				OutErrors.Add(FString::Printf(TEXT("Row=%d Field=Link: 不允許自接。"), Command.Id));
			}
			else if (Command.Montage && Command.Montage == Commands[*Target].Montage)
			{
				OutErrors.Add(FString::Printf(TEXT("Row=%d Field=Link: 與後續 ID %d 不得使用同一 Montage。"), Command.Id, Id));
			}
		}
	}
	// 拓樸消去不使用遞迴；清單很長或成環時不會耗盡呼叫堆疊。
	TArray<int32> Ready;
	for (int32 Index = 0; Index < Incoming.Num(); ++Index)
	{
		if (Incoming[Index] == 0) { Ready.Add(Index); }
	}
	for (int32 Cursor = 0; Cursor < Ready.Num(); ++Cursor)
	{
		for (const int32 Id : Commands[Ready[Cursor]].Link)
		{
			const int32* Target = IndexById.Find(Id);
			if (Target && --Incoming[*Target] == 0) { Ready.Add(*Target); }
		}
	}
	if (Ready.Num() != Commands.Num()) { OutErrors.Add(TEXT("Row=* Field=Link: 連接圖含循環；請移除形成循環的 Link。")); }
	// 沒有起手資格又沒有任何招式能接到它，代表這招永遠無法使用；多半是作者正在改 Link 的暫態，只警告不阻擋整表。
	for (int32 Index = 0; Index < Commands.Num(); ++Index)
	{
		if (!Commands[Index].bOpener && !HasIncoming[Index])
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("DataTables TableId=Command Row=%d 沒有起手資格，也沒有任何招式的 Link 指向它，永遠無法使用。"), Commands[Index].Id);
		}
	}
}

// 來源 CSV 與資產結構的詳細合理性檢查只編入 Editor；打包遊戲不需要部署 CSV 或 Editor API。
#if WITH_EDITOR
#include "DataTable/TndaDataTableValidation.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "TndaFighter.h"
#include <cstdlib>

namespace
{
	bool IsValidCameraShotName(const FString& Name)
	{
		const UEnum* CameraShotEnum = StaticEnum<ECombatCameraShot>();
		if (!CameraShotEnum)
		{
			return false;
		}

		const int64 Value = CameraShotEnum->GetValueByNameString(
			Name,
			EGetByNameFlags::CaseSensitive | EGetByNameFlags::CheckAuthoredName);
		const int32 Index = CameraShotEnum->GetIndexByValue(Value);
		return Value != INDEX_NONE
			&& Index != INDEX_NONE
			&& Value != CameraShotEnum->GetMaxEnumValue()
			&& !CameraShotEnum->HasMetaData(TEXT("Hidden"), Index)
			&& Name.Equals(CameraShotEnum->GetNameStringByValue(Value), ESearchCase::CaseSensitive);
	}
}

void TndaCommandValidation::ValidateSource(const UDataTable* Table, TArray<FString>& OutErrors)
{
	// 來源可讀、ImportKeyField、引號語法、表頭與 ID 唯一性由各表共用流程處理；這裡只定義 Command 十三欄契約，
	// 以及 ID 以外需要看原文的數值欄。Hitbox／Hurtboxes 是字串欄，匯入不會遺失原文，交由 Prepare 從 Row 檢查。
	const TArray<FString> Columns = { TEXT("ID"), TEXT("Title"), TEXT("Keys"), TEXT("Montage"), TEXT("PlayRate"), TEXT("Priority"), TEXT("CameraShot"), TEXT("Damage"), TEXT("Hitbox"), TEXT("Hurtboxes"), TEXT("Link"), TEXT("Opener"), TEXT("FaceOpponentOnEnd") };
	TndaDataTableValidation::ValidateCsvSource(Table, Columns,
		[](const TArray<const TCHAR*>& Cells, const TFunctionRef<void(const TCHAR*, const FString&)>& Error)
		{
			// Priority 可為負值，不要求 ID 的標準字串形式，但仍不得有尾隨文字或超出 int32 範圍。
			int32 Priority = 0;
			if (!TndaCommandData::ParseInteger(Cells[5], Priority, false)) { Error(TEXT("Priority"), TEXT("原始內容必須完整解析為 int32。")); }
			// strtod 回傳第一個未消耗字元；不能只用 Atof 接受 1abc 之類的部分轉換。
			// 同時檢查 double 解析值及轉成 Row 實際 float 後的值，拒絕縮窄後溢位成無限大或下溢成零的倍率。
			const FTCHARToUTF8 RateText(Cells[4]);
			char* End = nullptr;
			const double Rate = std::strtod(RateText.Get(), &End);
			if (End == RateText.Get() || *End != '\0' || !FMath::IsFinite(Rate) || Rate <= 0.0 || !FMath::IsFinite(static_cast<float>(Rate)) || static_cast<float>(Rate) <= 0.0f)
			{
				Error(TEXT("PlayRate"), TEXT("原始內容必須完整解析為可表示的有限正倍率。"));
			}
			if (!IsValidCameraShotName(Cells[6]))
			{
				Error(TEXT("CameraShot"), TEXT("必須完全符合 ECombatCameraShot 列舉名稱（含大小寫且不可有空白）。"));
			}
			// Damage 是 Damage 表的 ID 參照，寫法規則與 ID 相同；原生匯入會把非法文字靜默轉成 0，必須看原文。
			// Hitbox 與 Hurtboxes 同時留空代表無傷害招式，Damage 也必須留空，避免作者以為填了 ID 就會打人。
			const bool bNoDamageRow = FString(Cells[8]).TrimStartAndEnd().IsEmpty() && FString(Cells[9]).TrimStartAndEnd().IsEmpty();
			int32 Damage = 0;
			if (bNoDamageRow)
			{
				if (!FString(Cells[7]).IsEmpty()) { Error(TEXT("Damage"), TEXT("Hitbox 與 Hurtboxes 留空的無傷害招式，Damage 也必須留空。")); }
			}
			else if (!TndaCommandData::ParseInteger(Cells[7], Damage, true)) { Error(TEXT("Damage"), TEXT("原始內容必須是無多餘前置零的 int32 十進位 Damage ID。")); }
		}, OutErrors);
}

void TndaCommandValidation::ValidateMontage(const UAnimMontage* Montage, FName RowName, bool bNoDamage, bool bRowHasLink, TArray<FString>& OutErrors)
{
	// 呼叫端只傳入已成功載入的 Montage；保留 RowName 與資產路徑，讓同資產被多列引用時仍可定位來源。
	// 這裡只驗 Montage 及其 Sequence；角色 Skeleton 與實際 AnimGraph Slot 接線另由資產整合驗收確認。
	const auto Error = [&OutErrors, Montage, RowName](const TCHAR* Field, const TCHAR* Reason)
	{
		OutErrors.Add(FString::Printf(TEXT("Row=%s Montage=%s Field=%s: %s"), *RowName.ToString(), *Montage->GetPathName(), Field, Reason));
	};
	// 1. 單次攻擊靠 Montage 自然結束解除鎖定，因此要求自動淡出及唯一、不接續其他段落的 Section。
	// 先檢查 Section 數量，短路判斷可避免空陣列仍讀取第 0 段。
	if (!Montage->bEnableAutoBlendOut) { Error(TEXT("AutoBlendOut"), TEXT("必須開啟自動淡出，否則單次攻擊不能自然收尾。")); }
	if (Montage->CompositeSections.Num() != 1 || !Montage->CompositeSections[0].NextSectionName.IsNone()
		|| !FMath::IsNearlyZero(Montage->CompositeSections[0].GetTime()))
	{
		Error(TEXT("Sections"), TEXT("必須只有一段從零開始、Next=None 的非循環 Section。"));
	}
	if (!FMath::IsFinite(Montage->RateScale) || Montage->RateScale <= 0.0f) { Error(TEXT("RateScale"), TEXT("Montage 速率必須有限且大於零。")); }
	// 2. 檢查 Montage 實際使用的軌道，而不是 Skeleton 中登記的 Slot 總數；本週限定 DefaultSlot 單軌。
	// 即使軌道或片段數量已不合法，仍逐一檢查可讀取內容，讓一次回報包含完整問題。
	if (Montage->SlotAnimTracks.Num() != 1)
	{
		Error(TEXT("Slots"), TEXT("必須恰有一個 DefaultSlot。"));
	}
	for (const FSlotAnimationTrack& Slot : Montage->SlotAnimTracks)
	{
		if (Slot.SlotName != TEXT("DefaultSlot")) { Error(TEXT("Slots"), TEXT("Slot 必須是 DefaultSlot。")); }
		if (Slot.AnimTrack.AnimSegments.Num() != 1) { Error(TEXT("Segments"), TEXT("每招必須只有一段完整 AnimSequence。")); }
		for (const FAnimSegment& Segment : Slot.AnimTrack.AnimSegments)
		{
			// 3. 每個片段必須引用 AnimSequence，確認型別後才能安全讀取 Skeleton、長度及播放速率。
			const UAnimSequence* Sequence = Cast<UAnimSequence>(Segment.GetAnimReference());
			if (!Sequence) { Error(TEXT("Animation"), TEXT("片段必須引用 AnimSequence。")); continue; }
			if (!Montage->GetSkeleton() || !Sequence->GetSkeleton() || !Montage->GetSkeleton()->IsCompatibleForEditor(Sequence->GetSkeleton()))
			{
				Error(TEXT("Skeleton"), TEXT("Montage 與 Sequence 的 Skeleton 不相容。"));
			}
			// StartPos 是片段在 Montage 軌道的起點，AnimStart/EndTime 是 Sequence 的取樣範圍。
			// Week 11 起允許只取 Sequence 的一段：裁掉前段讓出招姿勢對齊判定幀、裁掉後段縮短收招，
			// 但片段仍須從 Montage 零點開始、範圍落在 Sequence 內且長度大於零，並只播放一次；浮點時間以近似比較吸收序列化誤差。
			const float SequenceLength = Sequence->GetPlayLength();
			if (!FMath::IsNearlyZero(Segment.StartPos) || Segment.AnimStartTime < -UE_KINDA_SMALL_NUMBER
				|| Segment.AnimEndTime > SequenceLength + UE_KINDA_SMALL_NUMBER
				|| Segment.AnimEndTime <= Segment.AnimStartTime + UE_KINDA_SMALL_NUMBER || Segment.LoopingCount != 1)
			{
				Error(TEXT("SegmentRange"), TEXT("片段須從 Montage 零點開始，取樣範圍落在 Sequence 內且長度大於零，並只播放一次。"));
			}
			// 4. 除 Row.PlayRate 外，資產本身也有倍率設定；這裡逐層拒絕停播、倒播與非有限數值。
			if (!FMath::IsFinite(Segment.AnimPlayRate) || Segment.AnimPlayRate <= 0.0f || !FMath::IsFinite(Sequence->RateScale) || Sequence->RateScale <= 0.0f)
			{
				Error(TEXT("SegmentRate"), TEXT("片段與 Sequence 速率必須有限且大於零。"));
			}
			// Montage 的時間軸也須在唯一片段的軌道終點結束，避免動畫已播完但仍有多餘尾段等待收尾。
			// 以 Notify 工具寫入後 SequenceLength 曾出現約 2e-5 秒的浮點漂移，因此用 KINDA_SMALL_NUMBER（1e-4 秒）而非預設 1e-8 比較。
			if (!FMath::IsFinite(Montage->GetPlayLength()) || Montage->GetPlayLength() <= 0.0f || !FMath::IsNearlyEqual(Montage->GetPlayLength(), Segment.GetEndPos(), UE_KINDA_SMALL_NUMBER))
			{
				Error(TEXT("Length"), TEXT("Montage 長度必須等於唯一 Slot 動畫軌道長度。"));
			}
		}
	}
	// 5. 通知是執行期唯一時間來源；缺漏／重複／錯序或與列資料的招式種類不符一律拒絕，取代 Week 07 的缺 Damage 警告。
	ValidateTiming(Montage, RowName, bNoDamage, bRowHasLink, OutErrors);
}
#endif
