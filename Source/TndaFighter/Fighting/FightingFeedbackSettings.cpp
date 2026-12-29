// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingFeedbackSettings.h"
#include "HAL/IConsoleManager.h"
#include "TndaFighter.h"

namespace
{
	int32 GetGameFlowFaultMode()
	{
		const IConsoleVariable* Fault = IConsoleManager::Get().FindConsoleVariable(TEXT("tnda.GameFlow.FailAsset"));
		return Fault ? Fault->GetInt() : 0;
	}
}

UNiagaraSystem* UFightingFeedbackSettings::FindAttackTrail(const UAnimMontage* Montage) const
{
	if (GetGameFlowFaultMode() == 5) { return nullptr; }
	for (const FFightingAttackTrail& Entry : AttackTrails)
	{
		if (Entry.Montage == Montage) { return Entry.TrailEffect; }
	}
	return nullptr;
}

FFightingFeedbackSelection UFightingFeedbackSettings::ResolveHitFeedback(const FFightingCombatFeedback& Feedback) const
{
	FFightingFeedbackSelection Selection;
	const bool bBlock = Feedback.Kind == EFightingContactFeedbackKind::Block;
	const TArray<FFightingAttackSound>& Sounds = bBlock ? BlockSounds : AttackSounds;
	if (const FFightingAttackSound* Entry = Sounds.FindByPredicate(
		[&Feedback](const FFightingAttackSound& Candidate) { return Candidate.Montage == Feedback.AttackMontage; }))
	{
		Selection.AttackSound = Entry->HitSound;
	}
	Selection.HurtSound = bBlock ? nullptr : HurtSound;
	Selection.HitEffect = bBlock ? BlockEffect : HitEffect;
	const int32 FaultMode = GetGameFlowFaultMode();
	if (FaultMode == 5)
	{
		Selection.HitEffect = nullptr;
		UE_LOG(LogTndaFighter, Log, TEXT("Game flow: optional hit effect skipped at combat playback"));
	}
	if (FaultMode == 6)
	{
		Selection.AttackSound = nullptr;
		Selection.HurtSound = nullptr;
		UE_LOG(LogTndaFighter, Log, TEXT("Game flow: optional attack and hurt sounds skipped at combat playback"));
	}
	Selection.Attenuation = ActionAttenuation;
	Selection.AttackVolume = bBlock ? BlockVolume : ActionVolume;
	Selection.HurtVolume = HurtVolume;
	Selection.Pitch = bBlock ? BlockPitch : ActionPitch;
	Selection.EffectScale = bBlock ? BlockEffectScale : HitEffectScale;
	Selection.EffectNormalOffset = bBlock ? BlockEffectNormalOffset : HitEffectNormalOffset;
	return Selection;
}

FFightingLandingFeedbackSelection UFightingFeedbackSettings::ResolveLandingFeedback() const
{
	FFightingLandingFeedbackSelection Selection;
	Selection.Sound = LandingSound;
	Selection.DustEffect = LandingDustEffect;
	Selection.RingEffect = LandingRingEffect;
	if (GetGameFlowFaultMode() == 5) { Selection.DustEffect = nullptr; Selection.RingEffect = nullptr; }
	if (GetGameFlowFaultMode() == 6) { Selection.Sound = nullptr; }
	Selection.Attenuation = LandingAttenuation;
	Selection.Volume = LandingVolume;
	Selection.Pitch = LandingPitch;
	Selection.DustScale = LandingDustScale;
	Selection.RingScale = LandingRingScale;
	return Selection;
}

FFightingBgmSelection UFightingFeedbackSettings::ResolveBgmCue(EFightingBgmCue Cue) const
{
	FFightingBgmSelection Selection;
	Selection.Sound = Cue == EFightingBgmCue::Stage ? StageBgm
		: Cue == EFightingBgmCue::Win ? WinBgm
		: Cue == EFightingBgmCue::Crisis ? CrisisBgm : LoseBgm;
	if (GetGameFlowFaultMode() == 7)
	{
		Selection.Sound = nullptr;
		UE_LOG(LogTndaFighter, Log, TEXT("Game flow: optional BGM skipped at combat playback"));
	}
	Selection.Volume = BgmVolume;
	Selection.FadeSeconds = BgmFadeSeconds;
	return Selection;
}

FFightingAnnouncementSelection UFightingFeedbackSettings::ResolveAnnouncementCue(EFightingAnnouncementCue Cue) const
{
	FFightingAnnouncementSelection Selection;
	const int32 RoundIndex = static_cast<int32>(Cue);
	if (RoundIndex <= static_cast<int32>(EFightingAnnouncementCue::Round5))
	{
		Selection.Sound = RoundAnnouncements.IsValidIndex(RoundIndex) ? RoundAnnouncements[RoundIndex] : nullptr;
	}
	else
	{
		switch (Cue)
		{
		case EFightingAnnouncementCue::Ready: Selection.Sound = ReadyAnnouncement; break;
		case EFightingAnnouncementCue::Fight: Selection.Sound = FightAnnouncement; break;
		case EFightingAnnouncementCue::Draw: Selection.Sound = DrawAnnouncement; break;
		case EFightingAnnouncementCue::RingOut: Selection.Sound = RingOutAnnouncement; break;
		case EFightingAnnouncementCue::TimeUp: Selection.Sound = TimeUpAnnouncement; break;
		case EFightingAnnouncementCue::KO: Selection.Sound = KoAnnouncement; break;
		default: break;
		}
	}
	Selection.Volume = AnnouncementVolume;
	Selection.Pitch = AnnouncementPitch;
	return Selection;
}

FFightingUiSoundSelection UFightingFeedbackSettings::ResolveUiSound(bool bPopup) const
{
	FFightingUiSoundSelection Selection;
	Selection.Sound = bPopup ? UiPopSound : UiClickSound;
	Selection.Volume = UiVolume;
	Selection.Pitch = UiPitch;
	return Selection;
}
