// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "LoadingPrototypeGameMode.generated.h"

/** entry 專用的 loading World；等待正式請求資源完成，無請求時清理並返回 entry。 */
UCLASS()
class ALoadingPrototypeGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	/** 啟用非同步準備結果輪詢；World 本身不持有跨關卡 Handle。 */
	ALoadingPrototypeGameMode();

protected:
	/** 輪詢有效請求的準備結果，交由 GameFlow 檢查階段展示完成後切往 stage1；失敗提示與確認退出亦由 GameFlow 處理。 */
	virtual void Tick(float DeltaSeconds) override;
	/** 下一 Tick 檢查 entry 請求，避免在 World 初始化堆疊內準備或返回主選單。 */
	virtual void BeginPlay() override;

private:
	/** 啟動正式非同步準備；直接開 loading 且無請求時，記錄原因並返回 entry。 */
	void BeginLoadingFlow();
};
