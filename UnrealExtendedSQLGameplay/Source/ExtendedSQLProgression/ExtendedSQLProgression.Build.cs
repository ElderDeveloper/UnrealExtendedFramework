// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedSQLProgression : ModuleRules
{
	public ExtendedSQLProgression(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.Add("ExtendedSQL");
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Json", "ExtendedSQLRules" });
	}
}
