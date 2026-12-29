// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Fighting/Camera/CombatCameraShot.h"
#include "TndaCommandData.generated.h"

class UAnimMontage;

/** 原生 CSV 的十一個資料欄；ID 被匯入器消耗為 Row Name，不在此重複宣告。 */
USTRUCT(BlueprintType)
struct TNDAFIGHTER_API FTndaCommandRow : public FTableRowBase
{
	GENERATED_BODY()

	/** UI 顯示名稱，可含中文、逗號或換行；不是唯一識別，本週不新增 HUD。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString Title;

	/** 單獨 X／Y，或方向在前的 4／6／8／2 加攻擊；不接受輸入歷史或多攻擊。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString Keys;

	/** /Game/Fighting/Anims 內的 Montage 短名，由 Reader 解析；此字串本身不構成 cook 引用。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString Montage;

	/** 單次播放倍率，必須有限且大於零；更新不改寫進行中的播放。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	float PlayRate = 1.0f;

	/** 先比較較大優先度，同值才比較組合與數值 ID；可為負值。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	int32 Priority = 0;

	/** 招式播放中的主鏡頭構圖；None 不要求特殊構圖。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	ECombatCameraShot CameraShot = ECombatCameraShot::None;

	/** 指向 Damage 表的整數 ID；有傷害招式必填，Editor 跨表檢查要求該 ID 存在，命中當下才查表取值。無傷害招式必須留空。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	int32 Damage = 0;

	/** 本招啟用的 Hitbox 骨骼名，hand_r／hand_l／foot_r 三選一；由作者指定，不從動畫推導。與 Hurtboxes 同時留空表示無傷害招式。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString Hitbox;

	/** 本招允許命中的對手 Hurtbox 清單，逗號分隔的 head／pelvis／calf_l／calf_r 非空子集，CSV 需以引號包住。與 Hitbox 同時留空表示無傷害招式。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString Hurtboxes;

	/** 合法後續招式 ID 的逗號清單；空白表示不能接招，Reader 拒絕空 token、重複及非法連接。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString Link;

	/** 起手資格：空白或 TRUE 可從待機／防禦直接起手，FALSE 只能經其他招式的 Link 進入；其他文字整表拒絕。
	 * 以字串保存原文而非 bool，因原生匯入會把空白或非法文字靜默轉成預設值，無法區分「未填」與「填錯」。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString Opener;

	/** 收招轉向（第 13 欄）：空白或 FALSE 為關閉、TRUE 為自然收招時瞬間轉向對手；其他文字整表拒絕。
	 * 與 Opener 相同以字串保存原文，才能分辨「未填」與「填錯」。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Command")
	FString FaceOpponentOnEnd;
};

/** 整理後的單招資料副本；角色只持有選中結果，不依賴原始 Row 或匯入器。 */
USTRUCT(BlueprintType)
struct TNDAFIGHTER_API FTndaCommand
{
	GENERATED_BODY()

	/** 從原生 Row Name 解析的 int32，排序比較整數而非字串。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	int32 Id = 0;

	/** 保留作者設定的顯示名稱。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	FString Title;

	/** 裁切 token 外圍空白後的語意條件，供觀察選中列；相同 Montage 不代表同一招。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	FString Keys;

	/** 已解析且被 GC 追蹤的強參照；Reimport 不更換呼叫者已取得的資產。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	TObjectPtr<UAnimMontage> Montage = nullptr;

	/** 本次選招的倍率快照。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	float PlayRate = 1.0f;

	/** 符合條件候選的第一排序依據。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	int32 Priority = 0;

	/** 本次選招的主鏡頭構圖快照。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	ECombatCameraShot CameraShot = ECombatCameraShot::None;

	/** 本招指向的 Damage ID 快照；扣血量不在此保存，命中當下另查 Damage 表。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	int32 DamageId = 0;

	/** Active 階段要開啟的 Hitbox 骨骼名；角色以此查找元件。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	FName Hitbox;

	/** 本招允許命中的對手 Hurtbox 骨骼名；清單外的接觸完全忽略。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	TArray<FName> Hurtboxes;

	/** 本次起招允許的後續 ID 副本；Reimport 不改寫此集合，接招時仍須用最新表格重選。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	TArray<int32> Link;

	/** 是否可從待機／防禦直接起手；false 的招式只是連段步驟，只在前一招的 Link 候選中出現。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	bool bOpener = true;

	/**
	 * 無傷害招式（例如越頂）：CSV 的 Hitbox 與 Hurtboxes 同時留空時為 true。此時 Hitbox 為 None、Hurtboxes 為空、
	 * DamageId 無意義，Link 必須為空，Montage 只能有一段離地 NotifyState；角色不開 Hitbox，也不會命中（ADR-0006）。
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	bool bNoDamage = false;

	/** 自然收招時是否瞬間轉向對手；預設 false。角色在起招時保存，收招清除招式資料前使用。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Command")
	bool bFaceOpponentOnEnd = false;

	/** 單一攻擊語意，僅 X 或 Y。 */
	UPROPERTY()
	FName Attack;

	/** 0 代表單鍵；其餘只為 4／6／8／2，不保存實體鍵位。 */
	UPROPERTY()
	int32 Direction = 0;
};

namespace TndaCommandData
{
	/** 完整解析 int32；拒絕溢位與尾隨文字，ID 另要求標準十進位寫法。 */
	TNDAFIGHTER_API bool ParseInteger(const FString& Text, int32& OutValue, bool bCanonicalId);

	/** 解析十種合法 Keys；只裁切 token 前後空白，不重排或修復非法輸入。 */
	TNDAFIGHTER_API bool ParseKeys(const FString& Text, FName& OutAttack, int32& OutDirection, FString& OutKeys);

	/** 只接受 ASCII 英數與底線的資產短名，拒絕路徑、副檔名與空白。 */
	TNDAFIGHTER_API bool IsMontageShortName(const FString& Text);

	/** 三個合法 Hitbox 骨骼名（hand_r、hand_l、foot_r）；同時是角色元件識別與 CSV token，角色端與資料端共用同一份定義。 */
	TNDAFIGHTER_API TConstArrayView<FName> HitboxNames();

	/** 四個合法 Hurtbox 骨骼名（head、pelvis、calf_l、calf_r）；同上為角色元件識別與 CSV token 的唯一來源。 */
	TNDAFIGHTER_API TConstArrayView<FName> HurtboxNames();

	/** 解析單一 Hitbox token；只裁切前後空白，必須恰為三者之一且區分大小寫，失敗時輸出 None。 */
	TNDAFIGHTER_API bool ParseHitbox(const FString& Text, FName& OutHitbox);

	/** 解析逗號分隔的 Hurtbox 清單；非空、無重複、每個 token 只裁切前後空白且必須為四者之一，失敗時清空輸出。 */
	TNDAFIGHTER_API bool ParseHurtboxes(const FString& Text, TArray<FName>& OutHurtboxes);

	/** 解析 Link 的標準整數 ID 清單；空整欄合法，裁切 token 外側空白，非法或重複時清空結果。 */
	TNDAFIGHTER_API bool ParseLinks(const FString& Text, TArray<int32>& OutLinks);

	/** 解析 Opener；裁切前後空白後，空白與 TRUE 為可起手、FALSE 為不可，區分大小寫，其他文字失敗並輸出 false。 */
	TNDAFIGHTER_API bool ParseOpener(const FString& Text, bool& bOutOpener);

	/** 解析 FaceOpponentOnEnd；裁切前後空白後，空白與 FALSE 為關閉、TRUE 為開啟，區分大小寫，其他文字失敗並輸出 false。 */
	TNDAFIGHTER_API bool ParseFaceOpponentOnEnd(const FString& Text, bool& bOutFace);
}
