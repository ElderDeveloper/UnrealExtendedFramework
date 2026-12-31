// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class ExtendedFoundationEditor : ModuleRules
{
	public ExtendedFoundationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Slate", "SlateCore", "ToolMenus" });
		PrivateDependencyModuleNames.AddRange(new[] { "ExtendedFoundation", "UnrealEd", "AssetRegistry", "Json", "DesktopPlatform", "ApplicationCore", "InputCore" });
		PrivateDependencyModuleNames.AddRange(new[] { "TraceAnalysis", "TraceServices", "Projects", "ContentBrowser" });
		foreach (string Tool in new[] { "cook", "report", "usage", "inventory" })
		{
			RuntimeDependencies.Add(Path.Combine(PluginDirectory, "Scripts", "ef_asset_" + Tool + ".py"), StagedFileType.NonUFS);
		}
	}
}
