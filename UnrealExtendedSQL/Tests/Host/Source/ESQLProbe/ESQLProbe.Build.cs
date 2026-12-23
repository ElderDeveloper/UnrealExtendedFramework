// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ESQLProbe : ModuleRules
{
	public ESQLProbe(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedSQL" });
		PrivateDependencyModuleNames.AddRange(new[] { "Json", "InputCore", "CoreOnline", "NetCore", "ExtendedSQLNet" });
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "SlateCore", "ToolMenus" });
		}
		RuntimeDependencies.Add("$(ProjectDir)/Content/Probe/Catalog.db", StagedFileType.UFS);
		RuntimeDependencies.Add("$(ProjectDir)/Content/SQL/campaign/...", StagedFileType.UFS);
		RuntimeDependencies.Add("$(ProjectDir)/Content/Expedition/...", StagedFileType.UFS);
	}
}
