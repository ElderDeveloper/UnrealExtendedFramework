// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedFirebaseEditor : ModuleRules
{
	public ExtendedFirebaseEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ExtendedFoundation",
			"ExtendedFirebaseShared",
			"ExtendedFirebaseRest",
			"ExtendedFirebase",
			"ExtendedFirebaseAdmin",
			"ExtendedFirebaseBlueprints",
			"ExtendedFirebaseAdminBlueprints",
			"DeveloperSettings",
			"UnrealEd",
			"Settings",
			"PropertyEditor",
			"ToolMenus",
			"ExtendedFoundationEditor",
			"Slate",
			"SlateCore",
			"InputCore",
			"Json",
			"JsonUtilities",
			"DesktopPlatform",
			"Projects",
			"GameplayTags",
			"AssetRegistry",
			"XmlParser"
		});

		ExtendedFirebaseLibrary.Apply(this, Target, false);
	}
}
