// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingCommandLinkNotify.h"
#include "FightingCharacter.h"
#include "Components/SkeletalMeshComponent.h"

namespace
{
	/** 主 Mesh 與播放身分共同辨識來源，避免同角色其他 Mesh 的數值 instance ID 恰好相同。 */
	void DispatchLinkNotify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
	{
		AFightingCharacter* Character = MeshComp ? Cast<AFightingCharacter>(MeshComp->GetOwner()) : nullptr;
		if (Character && MeshComp == Character->GetMesh()) { Character->HandleCommandLinkNotify(Animation, EventReference); }
	}
}

FString UFightingCommandLinkPreorderNotify::GetNotifyName_Implementation() const { return TEXT("CommandLink Preorder"); }
FString UFightingCommandLinkEnableNotify::GetNotifyName_Implementation() const { return TEXT("CommandLink Enable"); }
FString UFightingCommandLinkDisableNotify::GetNotifyName_Implementation() const { return TEXT("CommandLink Disable"); }

void UFightingCommandLinkPreorderNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	DispatchLinkNotify(MeshComp, Animation, EventReference);
}

void UFightingCommandLinkEnableNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	DispatchLinkNotify(MeshComp, Animation, EventReference);
}

void UFightingCommandLinkDisableNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	DispatchLinkNotify(MeshComp, Animation, EventReference);
}
