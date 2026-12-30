// Copyright Moon Punch Games. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class PlanTrialEditor : ModuleRules
{
	public PlanTrialEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Core", "CoreUObject", "Engine", "UnrealEd", "AssetRegistry", "UnrealExtendedFramework",
			"InputCore", "EnhancedInput", "GameplayTags", "DeveloperSettings", "Slate", "SlateCore"
		});
		if (File.Exists(Path.Combine(ModuleDirectory, "PlanTrialChest.cpp")))
		{
			PrivateDependencyModuleNames.AddRange(new[]
			{
				"ExtendedFoundation", "UnrealExtendedQuest", "ExtendedSQLRules", "ExtendedSQL",
				"ExtendedSave", "Json", "ClassViewer"
			});
			PrivateIncludePaths.Add(Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "Plugins", "UnrealExtendedQuest", "Source")));
		}
	}
}
