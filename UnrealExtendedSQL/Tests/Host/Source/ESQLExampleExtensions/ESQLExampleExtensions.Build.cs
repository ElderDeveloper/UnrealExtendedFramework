// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ESQLExampleExtensions : ModuleRules
{
	public ESQLExampleExtensions(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "Json", "ExtendedFoundation", "ExtendedSQLEditor" });
	}
}
