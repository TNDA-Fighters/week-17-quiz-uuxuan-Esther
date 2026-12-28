// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "TndaFighter.h"
#include "DataTable/TndaDataTableEditorValidation.h"
#include "Modules/ModuleManager.h"

#if !UE_BUILD_SHIPPING
namespace FightingPackagedAcceptance
{
	void Register();
	void Unregister();
}
namespace FightingCpuPackagedAcceptance
{
	/** 顯式 Development 命令列才啟用自主對戰驗收，一般啟動不掛回呼。 */
	void Register();
	/** 模組退出時解除自主對戰驗收回呼。 */
	void Unregister();
}
#endif

/** 主模組管理 Editor 的 DataTable Reimport 驗證，並僅在非 Shipping 且有顯式命令列時啟動打包驗收。 */
class FTndaFighterModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
#if WITH_EDITOR
		TndaDataTableEditorValidation::Register();
#endif
#if !UE_BUILD_SHIPPING
		FightingPackagedAcceptance::Register();
		FightingCpuPackagedAcceptance::Register();
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		TndaDataTableEditorValidation::Unregister();
#endif
#if !UE_BUILD_SHIPPING
		FightingPackagedAcceptance::Unregister();
		FightingCpuPackagedAcceptance::Unregister();
#endif
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE( FTndaFighterModule, TndaFighter, "TndaFighter" );

DEFINE_LOG_CATEGORY(LogTndaFighter)
