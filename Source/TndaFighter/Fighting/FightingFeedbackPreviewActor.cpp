// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingFeedbackPreviewActor.h"
#include "FightingFeedbackSettings.h"
#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "TndaFighter.h"

AFightingFeedbackPreviewActor::AFightingFeedbackPreviewActor()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("PreviewRoot"));
	SetActorEnableCollision(false);
	PrimaryActorTick.bCanEverTick = true;
}

bool AFightingFeedbackPreviewActor::Start(const UFightingFeedbackSettings* Settings, FName Kind, int32 AttackIndex)
{
	if (!IsValid(Settings) || !IsValid(GetWorld())) { return false; }
	Origin = GetActorLocation();
	int32 Spawned = 0;
	auto PlaySound = [this, &Spawned](USoundBase* Sound, float Volume, float Pitch, USoundAttenuation* Attenuation)
	{
		if (!IsValid(Sound)) { return; }
		if (UAudioComponent* Audio = UGameplayStatics::SpawnSoundAtLocation(this, Sound,
			GetActorLocation(), FRotator::ZeroRotator, Volume, Pitch, 0.0f, Attenuation))
		{
			Sounds.Add(Audio);
			++Spawned;
		}
	};
	auto PlayEffect = [this, &Spawned](UNiagaraSystem* System, FVector Location, FRotator Rotation, float Scale)
	{
		if (!IsValid(System)) { return; }
		if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			GetWorld(), System, Location, Rotation, FVector(Scale), true, true))
		{
			Effects.Add(Effect);
			++Spawned;
		}
	};
	if (Kind == TEXT("hit") || Kind == TEXT("block"))
	{
		FFightingCombatFeedback Feedback;
		Feedback.Kind = Kind == TEXT("block") ? EFightingContactFeedbackKind::Block : EFightingContactFeedbackKind::Hit;
		Feedback.AttackMontage = Settings->AttackSounds[AttackIndex].Montage;
		const FFightingFeedbackSelection Selection = Settings->ResolveHitFeedback(Feedback);
		PlaySound(Selection.AttackSound, Selection.AttackVolume, Selection.Pitch, Selection.Attenuation);
		if (Feedback.Kind == EFightingContactFeedbackKind::Hit)
		{
			PlaySound(Selection.HurtSound, Selection.HurtVolume, Selection.Pitch, Selection.Attenuation);
		}
		PlayEffect(Selection.HitEffect, Origin + FVector(0.0f, 0.0f, Selection.EffectNormalOffset),
			FRotator::ZeroRotator, Selection.EffectScale);
	}
	else if (Kind == TEXT("trail"))
	{
		UNiagaraSystem* System = Settings->FindAttackTrail(Settings->AttackSounds[AttackIndex].Montage);
		if (IsValid(System))
		{
			if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAttached(System, RootComponent,
				NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false,
				true, ENCPoolMethod::None, false))
			{
				Effect->SetWorldScale3D(FVector(Settings->TrailScale));
				Effect->Activate(true);
				Effects.Add(Effect);
				bMovingTrail = true;
				TrailAttackIndex = AttackIndex;
				++Spawned;
			}
		}
	}
	else if (Kind == TEXT("landing"))
	{
		const FFightingLandingFeedbackSelection Selection = Settings->ResolveLandingFeedback();
		PlaySound(Selection.Sound, Selection.Volume, Selection.Pitch, Selection.Attenuation);
		PlayEffect(Selection.DustEffect, Origin, FRotator::ZeroRotator, Selection.DustScale);
		PlayEffect(Selection.RingEffect, Origin, FRotator::ZeroRotator, Selection.RingScale);
	}
	UE_LOG(LogTndaFighter, Display, TEXT("FeedbackPreview: kind=%s attack=%d spawned=%d actor=%s"),
		*Kind.ToString(), AttackIndex + 1, Spawned, *GetName());
	return Spawned > 0;
}

void AFightingFeedbackPreviewActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	if (bMovingTrail)
	{
		// Ribbon 需要逐幀移動的發射點；用遊戲時間使暫停與慢動作自然作用於預覽。
		const float Phase = FMath::Min(Age / 0.6f, 1.0f);
		const float Arc = FMath::Sin(Phase * PI);
		const FVector Offset = TrailAttackIndex == 0 ? FVector(0.0f, Arc * 140.0f, Phase * 110.0f)
			: TrailAttackIndex == 1 ? FVector(0.0f, -Arc * 140.0f, Phase * 110.0f)
			: FVector(0.0f, Phase * 180.0f, -Arc * 70.0f);
		SetActorLocation(Origin + Offset);
		if (Phase >= 1.0f)
		{
			for (const TWeakObjectPtr<UNiagaraComponent>& Effect : Effects)
			{
				if (Effect.IsValid()) { Effect->Deactivate(); }
			}
			bMovingTrail = false;
		}
	}
	if (Age >= 2.0f) { Destroy(); }
}

void AFightingFeedbackPreviewActor::StopOwnedComponents()
{
	for (const TWeakObjectPtr<UAudioComponent>& Sound : Sounds)
	{
		if (Sound.IsValid()) { Sound->Stop(); }
	}
	for (const TWeakObjectPtr<UNiagaraComponent>& Effect : Effects)
	{
		if (Effect.IsValid()) { Effect->DeactivateImmediate(); }
	}
	Sounds.Reset();
	Effects.Reset();
}

void AFightingFeedbackPreviewActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UE_LOG(LogTndaFighter, Display, TEXT("FeedbackPreviewCleanup: actor=%s reason=%d sounds=%d effects=%d"),
		*GetName(), static_cast<int32>(EndPlayReason), Sounds.Num(), Effects.Num());
	StopOwnedComponents();
	Super::EndPlay(EndPlayReason);
}
