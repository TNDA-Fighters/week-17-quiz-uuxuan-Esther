// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingHealthComponent.h"

#include "TndaFighter.h"
#include "FightingCharacter.h"

UFightingHealthComponent::UFightingHealthComponent()
{
	// 生命值沒有隨時間變化的規則，不需要 Tick。
	PrimaryComponentTick.bCanEverTick = false;
}

void UFightingHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	// 每次進入世界都從滿血開始；停止 PIE 再重開就是課堂的歸零操作。
	ResetToMaxHealth();
}

void UFightingHealthComponent::ResetToMaxHealth()
{
	const int32 Previous = CurrentHealth;
	const int32 PreviousMax = MaxHealth;
	if (AFightingCharacter* Fighter = Cast<AFightingCharacter>(GetOwner())) { Fighter->ClearCommandBuffer(TEXT("HealthReset")); }
	// ClampMin 只限制 Editor 輸入，程式或舊資產仍可能帶入 0；統一在此修正，避免出現永遠為 0 的生命值。
	MaxHealth = FMath::Max(MaxHealth, 1);
	CurrentHealth = MaxHealth;
	// 開場與回合重設一律滿血，挑戰的待回滿狀態不跨回合。
	bChallengeRefillPending = false;
	ChallengeRefillCarry = 0.0f;
	if (Previous != CurrentHealth || PreviousMax != MaxHealth) { OnHealthChanged.Broadcast(this, CurrentHealth, MaxHealth); }
}

int32 UFightingHealthComponent::ApplyDamage(int32 Damage)
{
	// 正式命中即使傷害為 0 或血量已為 0 也清預約；只清輸入，不引入受擊中斷或 KO。
	if (Damage >= 0)
	{
		if (AFightingCharacter* Fighter = Cast<AFightingCharacter>(GetOwner())) { Fighter->ClearCommandBuffer(TEXT("Hit")); }
	}
	// 1. 只接受非負扣血量；資料表已保證 Damage ≥ 0，這裡再夾一次讓負值不會變成回血。
	const int32 Deducted = FMath::Clamp(Damage, 0, CurrentHealth);
	const int32 Previous = CurrentHealth;
	CurrentHealth -= Deducted;
	// 2. 只在從正值首次降到 0 時記錄；已為 0 的後續命中由攻擊者的命中 Log 呈現，這裡不重複。
	if (Previous > 0 && CurrentHealth == 0)
	{
		UE_LOG(LogTndaFighter, Log, TEXT("Health depleted: actor=%s max=%d"), *GetNameSafe(GetOwner()), MaxHealth);
	}
	if (Deducted > 0) { OnHealthChanged.Broadcast(this, CurrentHealth, MaxHealth); }
	return Deducted;
}

void UFightingHealthComponent::BeginChallengeRefill()
{
	if (bChallengeRefillPending) { return; }
	bChallengeRefillPending = true;
	ChallengeRefillCarry = 0.0f;
	UE_LOG(LogTndaFighter, Log, TEXT("Challenge refill pending: actor=%s hp=%d"), *GetNameSafe(GetOwner()), CurrentHealth);
}

void UFightingHealthComponent::TickChallengeRefill(float DeltaSeconds, float Seconds)
{
	if (!bChallengeRefillPending) { return; }
	MaxHealth = FMath::Max(MaxHealth, 1);
	// 固定速率：Seconds 秒補滿整條；被打掉一半時只需一半時間，與還剩多少血無關。
	ChallengeRefillCarry += MaxHealth * FMath::Max(DeltaSeconds, 0.0f) / FMath::Max(Seconds, KINDA_SMALL_NUMBER);
	const int32 Gain = FMath::FloorToInt(ChallengeRefillCarry);
	if (Gain <= 0) { return; }
	ChallengeRefillCarry -= Gain;
	const int32 Previous = CurrentHealth;
	CurrentHealth = FMath::Min(CurrentHealth + Gain, MaxHealth);
	if (Previous != CurrentHealth) { OnHealthChanged.Broadcast(this, CurrentHealth, MaxHealth); }
	if (CurrentHealth >= MaxHealth)
	{
		bChallengeRefillPending = false;
		ChallengeRefillCarry = 0.0f;
		UE_LOG(LogTndaFighter, Log, TEXT("Challenge refill: actor=%s hp=%d"), *GetNameSafe(GetOwner()), CurrentHealth);
	}
}

void UFightingHealthComponent::SetStartingHealth(int32 Value)
{
	MaxHealth = FMath::Max(MaxHealth, 1);
	const int32 Previous = CurrentHealth;
	CurrentHealth = FMath::Clamp(Value, 1, MaxHealth);
	if (Previous != CurrentHealth) { OnHealthChanged.Broadcast(this, CurrentHealth, MaxHealth); }
}
