// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedSQLRules : ModuleRules
{
	public ExtendedSQLRules(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.Add("ExtendedSQLNet");
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Json", "ExtendedFoundation", "ExtendedSQL" });
	}
}
