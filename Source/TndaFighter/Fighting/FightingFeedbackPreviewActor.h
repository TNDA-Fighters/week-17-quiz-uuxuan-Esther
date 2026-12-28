// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FightingFeedbackPreviewActor.generated.h"

class UAudioComponent;
class UNiagaraComponent;
class UFightingFeedbackSettings;

/** 除錯預覽專用的無碰撞展示物件；不綁定正式角色或回合事件。 */
UCLASS(NotBlueprintable, Transient)
class TNDAFIGHTER_API AFightingFeedbackPreviewActor : public AActor
{
	GENERATED_BODY()

public:
	/** 建立不阻擋角色、牆與攻擊的展示根元件。 */
	AFightingFeedbackPreviewActor();
	/** 對已驗證的單一種類啟動 DA 選材與聲光；缺全部素材回傳 false。 */
	bool Start(const UFightingFeedbackSettings* Settings, FName Kind, int32 AttackIndex);
	/** 用遊戲秒推進展示軌跡與自然結束期限。 */
	virtual void Tick(float DeltaSeconds) override;
	/** 停止此物件建立的聲光，不清正式角色元件。 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** 展示物件銷毀與 PIE 結束共用，清理呼叫可重入。 */
	void StopOwnedComponents();
	/** 自己建立的 3D 聲音，停止時不碰 BGM、播報或 UI。 */
	TArray<TWeakObjectPtr<UAudioComponent>> Sounds;
	/** 自己建立的 Niagara，位置特效與附掛 Ribbon 一併清理。 */
	TArray<TWeakObjectPtr<UNiagaraComponent>> Effects;
	/** 只有拖尾需要移動發射點；停止發射後等待自然消散。 */
	bool bMovingTrail = false;
	/** DA 的三招順序用於展示右手、左手、右腳各自的軌跡方向。 */
	int32 TrailAttackIndex = 0;
	/** 展示壽命使用遊戲秒，暫停時停止。 */
	float Age = 0.0f;
	/** 對攝影機的固定起點，不跟隨正式角色移動。 */
	FVector Origin = FVector::ZeroVector;
};
