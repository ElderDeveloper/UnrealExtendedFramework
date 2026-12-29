// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class PlanTrialEditor : ModuleRules
{
	public PlanTrialEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Core", "CoreUObject", "Engine", "UnrealEd", "AssetRegistry", "UnrealExtendedFramework"
		});
	}
}
