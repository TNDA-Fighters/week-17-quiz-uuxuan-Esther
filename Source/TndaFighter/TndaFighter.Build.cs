// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

using UnrealBuildTool;

public class TndaFighter : ModuleRules
{
	public TndaFighter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			// Project Settings 的表格登記需在遊戲組態保留設定載入能力。
			"DeveloperSettings",
			"Niagara",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
				// 對戰準備在遊戲組態查核已設定硬相依，區分合法留空與遺失資源。
				"AssetRegistry",
				"AnimGraphRuntime",
				"AudioMixer",
				"MoviePlayer",
				// WBP 離屏繪製、渲染同步與貼圖快照使用引擎 GPU 資源。
				"RenderCore",
				"RHI",
				// 共用訊息框以 FReply 消耗遮罩及鍵盤事件，需要直接連結 SlateCore。
				"SlateCore"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
			// PIE 驗收從平台映射取得真實鍵盤裝置；IPlatformInputDeviceMapper 的匯出由 ApplicationCore 提供。
			PrivateDependencyModuleNames.Add("ApplicationCore");
		}

		PublicIncludePaths.AddRange(new string[] {
			"TndaFighter"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
