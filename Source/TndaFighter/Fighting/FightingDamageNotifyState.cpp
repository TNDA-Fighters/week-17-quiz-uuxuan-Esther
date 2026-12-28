// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingDamageNotifyState.h"

#include "Components/SkeletalMeshComponent.h"
#include "FightingCharacter.h"

FString UFightingDamageNotifyState::GetNotifyName_Implementation() const
{
	return TEXT("Damage");
}

void UFightingDamageNotifyState::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	// Montage 預覽視窗的 Mesh 沒有格鬥角色擁有者；其他 Actor 播放同一 Montage 也不應觸發判定。
	if (AFightingCharacter* Character = MeshComp ? Cast<AFightingCharacter>(MeshComp->GetOwner()) : nullptr)
	{
		if (MeshComp == Character->GetMesh()) { Character->BeginActiveHitbox(Animation, EventReference); }
	}
}

void UFightingDamageNotifyState::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	if (AFightingCharacter* Character = MeshComp ? Cast<AFightingCharacter>(MeshComp->GetOwner()) : nullptr)
	{
		if (MeshComp == Character->GetMesh()) { Character->EndActiveHitbox(Animation, EventReference); }
	}
	Super::NotifyEnd(MeshComp, Animation, EventReference);
}

void UFightingDamageNotifyState::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
	// Begin 若受引擎 TriggerOffset 影響略早於實際 Damage 邊界，下一次有效取樣才開啟；不延伸傷害區間。
	if (AFightingCharacter* Character = MeshComp ? Cast<AFightingCharacter>(MeshComp->GetOwner()) : nullptr)
	{
		if (MeshComp == Character->GetMesh()) { Character->BeginActiveHitbox(Animation, EventReference); }
	}
}
