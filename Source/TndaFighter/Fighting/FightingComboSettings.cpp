// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingComboSettings.h"

UFightingComboSettings::UFightingComboSettings()
{
	// 與 UTndaDataTableSettings 相同放在 Project Settings > Game；SectionName 決定左側清單的內部識別，DisplayName 由 UCLASS meta 提供。
	CategoryName = TEXT("Game");
	SectionName = TEXT("TndaComboTuning");
}

const UFightingComboSettings* UFightingComboSettings::Get()
{
	// GetDefault 回傳 CDO；Project Settings 的編輯直接改寫 CDO，所以呼叫端每次命中重新取用即可拿到最新值，不必訂閱變更事件。
	return GetDefault<UFightingComboSettings>();
}
