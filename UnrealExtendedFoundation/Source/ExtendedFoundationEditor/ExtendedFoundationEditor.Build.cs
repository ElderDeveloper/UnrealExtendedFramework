// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedFoundationEditor : ModuleRules
{
	public ExtendedFoundationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Slate", "SlateCore", "ToolMenus" });
		PrivateDependencyModuleNames.AddRange(new[] { "ExtendedFoundation", "UnrealEd", "AssetRegistry", "Json", "DesktopPlatform", "ApplicationCore", "InputCore" });
	}
}
