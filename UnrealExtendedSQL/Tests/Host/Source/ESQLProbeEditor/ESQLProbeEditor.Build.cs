// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ESQLProbeEditor : ModuleRules
{
	public ESQLProbeEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedSQL", "ESQLProbe",
			"BlueprintGraph", "UnrealEd", "KismetCompiler", "Kismet", "Json", "ExtendedSQLEditor", "ExtendedFoundation", "ExtendedSQLNodes" });
	}
}
