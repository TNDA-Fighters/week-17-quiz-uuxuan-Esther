// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FightingCombatFeedback.generated.h"

class AFightingCharacter;
class UAnimMontage;

UENUM(BlueprintType)
enum class EFightingContactFeedbackKind : uint8
{
	Hit,
	Block
};

/** 由正式命中結算發布的表現資料；不參與傷害或回合仲裁。 */
USTRUCT(BlueprintType)
struct FFightingCombatFeedback
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	int32 Match = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	int32 Round = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	int64 AttackSequence = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	TObjectPtr<AFightingCharacter> Attacker;
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	TObjectPtr<AFightingCharacter> Target;
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	TObjectPtr<UAnimMontage> AttackMontage;
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	EFightingContactFeedbackKind Kind = EFightingContactFeedbackKind::Hit;
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	FVector Location = FVector::ZeroVector;
	/** 由受擊膠囊表面指向攻擊球心。 */
	UPROPERTY(BlueprintReadOnly, Category = "Fighting|Feedback")
	FVector Normal = FVector::ForwardVector;
};
