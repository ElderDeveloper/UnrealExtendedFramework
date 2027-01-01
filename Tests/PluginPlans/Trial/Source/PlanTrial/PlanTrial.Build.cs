// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using System.IO;
using System.Linq;
using UnrealBuildTool;

public class PlanTrial : ModuleRules
{
	public PlanTrial(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation", "GameplayTags" });

		bool bDevelopment = Target.Configuration == UnrealTargetConfiguration.Development
			|| Target.Configuration == UnrealTargetConfiguration.DebugGame
			|| Target.Configuration == UnrealTargetConfiguration.Debug;
		PrivateDefinitions.Add("PLAN_TRIAL_DEVELOPMENT=" + (bDevelopment ? "1" : "0"));
		if (!bDevelopment) return;

		string Plugins = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "Plugins"));
		PrivateIncludePaths.Add(Path.Combine(Plugins, "UnrealExtendedDebug", "Tests", "Integration"));
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"ExtendedDebug", "UnrealExtendedFramework", "Slate", "SlateCore"
		});

		bool bSentinel = File.Exists(Path.Combine(Plugins, "UnrealExtendedPerfSentinel", "UnrealExtendedPerfSentinel.uplugin"))
			&& !Target.DisablePlugins.Contains("UnrealExtendedPerfSentinel");
		PrivateDefinitions.Add("PLAN_TRIAL_SENTINEL=" + (bSentinel ? "1" : "0"));
		if (bSentinel) PrivateDependencyModuleNames.AddRange(new[] { "UnrealExtendedPerfSentinel", "TraceLog" });
	}
}
