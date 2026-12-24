// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedSQLNodes : ModuleRules
{
	public ExtendedSQLNodes(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "BlueprintGraph", "ExtendedSQL" });
		PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "KismetCompiler", "ExtendedFoundation", "Json" });
	}
}
