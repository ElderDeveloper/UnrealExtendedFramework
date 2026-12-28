// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedSQLEffects : ModuleRules
{
	public ExtendedSQLEffects(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Projects", "UnrealExtendedFrameworkLog" });
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Json", "GameplayTags",
			"ExtendedFoundation", "ExtendedSQL", "ExtendedSQLRules", "ExtendedSQLAttributes" });
	}
}
