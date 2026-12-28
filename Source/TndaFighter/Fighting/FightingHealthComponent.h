// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FightingHealthComponent.generated.h"

/**
 * 格鬥角色的生命值元件，由 `AFightingCharacter` 建構子建立並掛在玩家與 CPU 共用基底。
 *
 * 扣血用直接減法並夾在 0，不走 `TakeDamage` 框架；歸零時只記一次 Log，不倒地、不 KO、不重設。
 * 生命值不隨 Reimport 或攻擊收尾重設；BeginPlay 及 GameMode 的完整回合 Reset 才回到 MaxHealth。
 */
UCLASS(ClassGroup=(Fighting), meta=(BlueprintSpawnableComponent))
class TNDAFIGHTER_API UFightingHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** 正式 HP 變更通知；扣血或補滿完成後發布，不代表命中、KO 或回合已結算。 */
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHealthChanged, UFightingHealthComponent*, Source, int32, Current, int32, Maximum);
	UPROPERTY(BlueprintAssignable, Category="Fighting Health")
	FHealthChanged OnHealthChanged;

	/** 元件不需要 Tick；生命值只在命中當下由攻擊者呼叫 `ApplyDamage()` 改變。 */
	UFightingHealthComponent();

	/**
	 * 命中當下扣除生命值並夾在 0；回傳實際扣除量（已為 0 或傳入 0 時為 0）。
	 * 非負傷害一律清除擁有角色的指令預約，包含零傷害與已歸零的命中；不取消攻擊或關閉窗口。
	 * 負值視為 0，不提供回血。從正值首次降到 0 時記一次 Log，之後的命中仍回傳 0 且不再重複記錄。
	 * 實際扣除量大於 0 才發布 OnHealthChanged，通知時 HP 已完成更新；零變化不發假事件。
	 */
	UFUNCTION(BlueprintCallable, Category="Fighting Health")
	int32 ApplyDamage(int32 Damage);

	/**
	 * 把目前生命值設回 `MaxHealth`，同時把低於 1 的 MaxHealth 修正為 1。
	 * 一併清除擁有角色的預約；僅補滿 HP 不能解除 KO／Victory，完整重設由 GameMode 管理。
	 * `BeginPlay`、角色 Reset 與不依賴 World 的測試共用；不開放給 Blueprint 當作再戰入口。
	 * 補滿或修正上限使數值改變才發布 OnHealthChanged；已滿血且上限未修正時不重複通知。
	 */
	void ResetToMaxHealth();

	/** 生命值上限；Class Defaults 可調，最小 1，預設 100。修改後在下一次 BeginPlay 生效。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Fighting Health", meta=(ClampMin="1"))
	int32 MaxHealth = 100;

	/** 目前生命值；只由本元件寫入，範圍 0～MaxHealth，BeginPlay 前為 0。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="Fighting Health")
	int32 CurrentHealth = 0;

protected:
	/** 進入世界時把生命值設滿；角色 Blueprint 保存的 MaxHealth 在此時讀取。 */
	virtual void BeginPlay() override;
};
