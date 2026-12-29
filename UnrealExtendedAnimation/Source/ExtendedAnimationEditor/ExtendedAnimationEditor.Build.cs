// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedAnimationEditor : ModuleRules
{
	public ExtendedAnimationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedAnimation" });
		PrivateDependencyModuleNames.AddRange(new[] {
			"PhysicsCore", "ExtendedFoundation", "ExtendedAnimationShaders", "AssetDefinition", "AssetRegistry", "AssetTools", "UnrealEd",
			"Slate", "SlateCore", "InputCore", "PropertyEditor", "Settings", "Json", "JsonUtilities",
			"ContentBrowser", "ExtendedFoundationEditor", "ToolMenus", "Projects", "GraphEditor", "BlueprintGraph", "GeometryCore", "GeometryFramework", "RenderCore", "RHI", "Sockets"
		});
	}
}
