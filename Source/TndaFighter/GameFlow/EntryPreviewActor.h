// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EntryPreviewActor.generated.h"

class UAnimMontage;
class UMaterialInstanceDynamic;
class USkeletalMeshComponent;

/** 放在 entry 關卡的輕量展示角色；位置、模型與動作由關卡實例設定。 */
UCLASS()
class AEntryPreviewActor : public AActor
{
	GENERATED_BODY()

public:
	/** 遊戲預設隱藏；Editor 編輯時仍可見，不覆寫關卡的模型配置。 */
	AEntryPreviewActor();
	/** 開始隱藏的展示動畫與材質準備；配置錯誤時只記錯並保持隱藏。 */
	virtual void BeginPlay() override;
	/** 以真實時間等待姿勢就緒及推進淡入；完成後停止 Actor Tick。 */
	virtual void Tick(float DeltaSeconds) override;
	/** 解除骨架完成事件及材質引用，避免舊 World 繼續推進效果。 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** 只接受目前展示動畫已推進後的骨架完成事件，不把初始化參考姿勢當作就緒。 */
	void HandleBoneTransformsFinalized();
	/** 同步所有展示材質槽；參數只作用於本 Actor 的 MID。 */
	void SetPreviewOpacity(float Opacity);

	/** 關卡中的 Mesh 元件可調整模型，不建立戰鬥角色或 AnimBP。 */
	UPROPERTY(VisibleAnywhere, Category="Entry Preview")
	TObjectPtr<USkeletalMeshComponent> PreviewMesh;
	/** 關卡實例指定的循環展示動作；缺少或骨架不符時保持隱藏，不補載戰鬥資源。 */
	UPROPERTY(EditInstanceOnly, Category="Entry Preview")
	TObjectPtr<UAnimMontage> PreviewMontage;
	/** 關卡各槽的展示專用材質複本；EndPlay 釋放，不改動共用材質。 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PreviewMaterials;
	/** 配對骨架完成事件的註冊與 EndPlay 解除。 */
	FDelegateHandle BoneTransformsFinalizedHandle;
	/** 單調真實秒；不受 World 時間倍率或固定幀數影響。 */
	double StartupTime = 0.0;
	/** 實際解除隱藏的真實秒；負值代表尚未開始淡入。 */
	double FadeStartTime = -1.0;
	/** 僅由有效展示動畫的骨架完成事件設為 true。 */
	bool bPreviewPoseReady = false;
};
