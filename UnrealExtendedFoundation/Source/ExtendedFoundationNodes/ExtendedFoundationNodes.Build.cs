// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedFoundationNodes : ModuleRules
{
	public ExtendedFoundationNodes(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "GameplayTags",
			"BlueprintGraph", "KismetCompiler", "UnrealEd", "ExtendedFoundation" });
	}
}
