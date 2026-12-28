// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "TndaDataTableSettings.generated.h"

class UDataTable;

/** Project Settings 的表格登記；每個 GameInstance 只在初始化時讀取一次。 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Tnda Data Tables"))
class TNDAFIGHTER_API UTndaDataTableSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** 將設定放在 Project > Game，實際清單保存於 DefaultGame.ini。 */
	UTndaDataTableSettings();

	/** TableId 對應唯一資料表；更換登記需重開 PIE，既有表格 Reimport 則可同次生效。 */
	UPROPERTY(Config, EditAnywhere, Category="Data Tables")
	TMap<FName, TSoftObjectPtr<UDataTable>> Tables;
};
