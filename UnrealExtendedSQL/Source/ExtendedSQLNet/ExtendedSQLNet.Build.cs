// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedSQLNet : ModuleRules
{
	public ExtendedSQLNet(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedSQL" });
		PrivateDependencyModuleNames.AddRange(new[] { "NetCore", "Json", "SQLiteCore", "ExtendedFoundation", "GameplayTags" });
	}
}
