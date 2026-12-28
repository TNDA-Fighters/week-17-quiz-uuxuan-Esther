// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "EntryPreviewActor.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TndaFighter.h"

namespace
{
	const FName EntryPreviewOpacity(TEXT("EntryPreviewOpacity"));
	constexpr double StartupDelay = 1.0;
	constexpr double FadeDuration = 0.5;
}

AEntryPreviewActor::AEntryPreviewActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	// Actor Hidden In Game 不影響 Editor 編輯，並涵蓋 BeginPlay 前的遊戲畫面。
	SetActorHiddenInGame(true);
	PreviewMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("PreviewMesh"));
	RootComponent = PreviewMesh;
	PreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PreviewMesh->SetGenerateOverlapEvents(false);
	PreviewMesh->SetCastHiddenShadow(false);
}

void AEntryPreviewActor::BeginPlay()
{
	Super::BeginPlay();
	StartupTime = FPlatformTime::Seconds();
	// 舊關卡可能序列化原本的可見預設值；在任何動畫或材質初始化前再次保護。
	SetActorHiddenInGame(true);
	PreviewMesh->SetCastHiddenShadow(false);
	USkeletalMesh* Mesh = PreviewMesh->GetSkeletalMeshAsset();
	if (!PreviewMontage || !Mesh)
	{
		UE_LOG(LogTndaFighter, Error, TEXT("Entry preview actor %s requires a Skeletal Mesh and Preview Montage in entry.umap"), *GetName());
		return;
	}
	if (!PreviewMontage->GetSkeleton() || PreviewMontage->GetSkeleton() != Mesh->GetSkeleton())
	{
		UE_LOG(LogTndaFighter, Error, TEXT("Entry preview actor %s has incompatible mesh and montage skeletons"), *GetName());
		return;
	}
	if (PreviewMesh->GetNumMaterials() == 0)
	{
		UE_LOG(LogTndaFighter, Error, TEXT("Entry preview actor %s requires preview fade materials"), *GetName());
		return;
	}
	for (int32 Slot = 0; Slot < PreviewMesh->GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* Material = PreviewMesh->GetMaterial(Slot);
		float Opacity = 0.0f;
		if (!Material || !Material->GetScalarParameterValue(FMaterialParameterInfo(EntryPreviewOpacity), Opacity))
		{
			UE_LOG(LogTndaFighter, Error, TEXT("Entry preview actor %s material slot %d requires EntryPreviewOpacity"), *GetName(), Slot);
			return;
		}
		UMaterialInstanceDynamic* DynamicMaterial = PreviewMesh->CreateDynamicMaterialInstance(Slot);
		if (!DynamicMaterial)
		{
			UE_LOG(LogTndaFighter, Error, TEXT("Entry preview actor %s failed to create fade material for slot %d"), *GetName(), Slot);
			return;
		}
		PreviewMaterials.Add(DynamicMaterial);
	}
	SetPreviewOpacity(0.0f);
	// 隱藏不代表暫停動畫：首次渲染前也須完成動畫評估與骨架更新。
	PreviewMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	PreviewMesh->bEnableUpdateRateOptimizations = false;
	PreviewMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	PreviewMesh->PlayAnimation(PreviewMontage, true);
	// 初始化可能同步完成參考姿勢；播放之後才訂閱，並在回呼核對有效動畫時間。
	BoneTransformsFinalizedHandle = PreviewMesh->RegisterOnBoneTransformsFinalizedDelegate(
		FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this, &AEntryPreviewActor::HandleBoneTransformsFinalized));
	AddTickPrerequisiteComponent(PreviewMesh);
	SetActorTickEnabled(true);
}

void AEntryPreviewActor::HandleBoneTransformsFinalized()
{
	const UAnimSingleNodeInstance* Animation = PreviewMesh->GetSingleNodeInstance();
	if (Animation && Animation->GetAnimationAsset() == PreviewMontage && Animation->IsPlaying()
		&& Animation->GetCurrentTime() > 0.0f && !PreviewMesh->bForceRefpose
		&& !PreviewMesh->GetComponentSpaceTransforms().IsEmpty())
	{
		bPreviewPoseReady = true;
	}
}

void AEntryPreviewActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double Now = FPlatformTime::Seconds();
	if (FadeStartTime < 0.0)
	{
		if (!bPreviewPoseReady || Now - StartupTime < StartupDelay)
		{
			return;
		}
		// 從實際解除隱藏時算起，長幀不會把隱藏等待直接算進淡入。
		FadeStartTime = Now;
		SetPreviewOpacity(0.0f);
		SetActorHiddenInGame(false);
	}
	const float Opacity = static_cast<float>(FMath::Clamp((Now - FadeStartTime) / FadeDuration, 0.0, 1.0));
	SetPreviewOpacity(Opacity);
	if (Opacity >= 1.0f)
	{
		PreviewMesh->UnregisterOnBoneTransformsFinalizedDelegate(BoneTransformsFinalizedHandle);
		BoneTransformsFinalizedHandle.Reset();
		SetActorTickEnabled(false);
	}
}

void AEntryPreviewActor::SetPreviewOpacity(float Opacity)
{
	for (UMaterialInstanceDynamic* Material : PreviewMaterials)
	{
		Material->SetScalarParameterValue(EntryPreviewOpacity, Opacity);
	}
}

void AEntryPreviewActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetActorTickEnabled(false);
	if (BoneTransformsFinalizedHandle.IsValid())
	{
		PreviewMesh->UnregisterOnBoneTransformsFinalizedDelegate(BoneTransformsFinalizedHandle);
		BoneTransformsFinalizedHandle.Reset();
	}
	PreviewMaterials.Reset();
	bPreviewPoseReady = false;
	FadeStartTime = -1.0;
	Super::EndPlay(EndPlayReason);
}
