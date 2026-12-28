// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "TndaMessageConfirmationRecorder.generated.h"

class USystemMessageBox;

/** 僅供 Automation 接收公開動態確認事件；測試暫存物件不管理介面或退出，結束前解除訂閱。 */
UCLASS(Transient, NotBlueprintable)
class UTndaMessageConfirmationRecorder : public UObject
{
	GENERATED_BODY()
public:
	/** 此測試收到的確認通知次數；不讀訊息框內部防重入旗標。 */
	int32 Count = 0;
	/** 動態 Delegate 必須使用反射函式；只記公開通知，不代替 GameFlow 確認或退出流程。 */
	UFUNCTION()
	void Record(USystemMessageBox* Source) { ++Count; }
};
