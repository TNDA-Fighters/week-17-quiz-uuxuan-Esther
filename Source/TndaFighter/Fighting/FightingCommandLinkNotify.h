// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "FightingCommandLinkNotify.generated.h"

/** 教材 CommandLinkPreorderNotify：標記允許開始保存下一次語意輸入的位置。 */
UCLASS(const, meta = (DisplayName = "CommandLink Preorder"))
class UFightingCommandLinkPreorderNotify : public UAnimNotify
{
	GENERATED_BODY()
public:
	/** Montage Editor 的教材名稱；通知沒有另外保存時間或可編輯的招式欄位。 */
	virtual FString GetNotifyName_Implementation() const override;
	/** 保留 EventReference 的 instance 身分；預覽或非角色主 Mesh 安全忽略。 */
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};

/** 教材 CommandLinkEnableNotify：標記可以消耗預約並接招的位置。 */
UCLASS(const, meta = (DisplayName = "CommandLink Enable"))
class UFightingCommandLinkEnableNotify : public UAnimNotify
{
	GENERATED_BODY()
public:
	/** 顯示教材的接招窗口名稱。 */
	virtual FString GetNotifyName_Implementation() const override;
	/** 處理當下已跨過 Disable 時不補接，不使用排隊時的動畫位置。 */
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};

/** 教材 CommandLinkDisableNotify：標記接招窗口結束與 Recovery 起點。 */
UCLASS(const, meta = (DisplayName = "CommandLink Disable"))
class UFightingCommandLinkDisableNotify : public UAnimNotify
{
	GENERATED_BODY()
public:
	/** 顯示教材的關窗名稱。 */
	virtual FString GetNotifyName_Implementation() const override;
	/** 同幀其他通知可能亂序；仍由角色依目前 instance 位置統一清理。 */
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
