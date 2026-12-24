// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedSQL : ModuleRules
{
	public ExtendedSQL(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation" });
		PrivateDependencyModuleNames.AddRange(new[] { "SQLiteCore", "Json", "GameplayTags" });
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.Add("bcrypt.lib");
		}
		// The forced-exit instrumentation exists only in the standalone acceptance host.
		bool Probe = Target.Name == "ESQLProbe" || Target.Name == "ESQLProbeEditor";
		PublicDefinitions.Add("ESQL_PROBE=" + (Probe ? "1" : "0"));
	}
}
