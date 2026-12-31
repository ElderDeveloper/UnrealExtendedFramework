// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedSQL : ModuleRules
{
	public ExtendedSQL(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation" });
		PrivateDependencyModuleNames.AddRange(new[] { "SQLiteCore", "Json", "GameplayTags" });
		// Keep platform extensions (including console targets) opt-in until their SQLite build is qualified.
		bool bMemoryVfs = Target.Platform == UnrealTargetPlatform.Linux || Target.Platform == UnrealTargetPlatform.LinuxArm64 ||
			Target.Platform == UnrealTargetPlatform.Mac || Target.Platform == UnrealTargetPlatform.Android ||
			Target.Platform == UnrealTargetPlatform.IOS;
		PrivateDefinitions.Add("ESQL_WITH_MEMORY_VFS=" + (bMemoryVfs ? "1" : "0"));
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.Add("bcrypt.lib");
		}
	}
}
