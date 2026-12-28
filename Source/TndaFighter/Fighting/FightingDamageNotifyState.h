// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "FightingDamageNotifyState.generated.h"

/**
 * 攻擊 Montage 的 Active 階段標記，Montage Editor 顯示名稱為 `Damage`，沒有任何可編輯欄位。
 *
 * 它不決定用哪個 Hitbox 或能打哪些 Hurtbox；那些來自 Command 資料（ADR-0003）。
 * NotifyBegin／NotifyEnd 只把擁有者轉型為 `AFightingCharacter` 並轉呼叫 BeginActiveHitbox／EndActiveHitbox；
 * 擁有者不是格鬥角色（Montage 預覽、其他角色）時直接忽略。
 */
UCLASS(meta=(DisplayName="Damage"))
class TNDAFIGHTER_API UFightingDamageNotifyState : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	/** Montage Editor 軌道上顯示的名稱固定為 Damage，與規格及教材用語一致。 */
	virtual FString GetNotifyName_Implementation() const override;

	/** Active 階段開始：帶 instance 身分，僅當此刻仍位於實際 Damage 範圍才開碰撞。 */
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	/** Begin 觸發偏移略早時由後續取樣補開；每次仍核對原 instance 與半開傷害區間。 */
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;

	/** Active 階段結束：通知擁有角色關閉 Hitbox；FinishAttack 另有保險，不只靠這裡。 */
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
