// Copyright Moon Punch Games. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class UnrealExtendedFrameworkEditor : ModuleRules
{
	public UnrealExtendedFrameworkEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory));

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"Slate",
				"SlateCore"
			}
		);

		if (Target.Type == TargetType.Editor)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"UnrealEd",
					"BlueprintGraph",
					"GraphEditor",
					"AnimGraph",
					"AnimGraphRuntime",
					"UnrealExtendedFramework",
				}
			);

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"EditorStyle",
				"KismetCompiler",
				"KismetWidgets",
				"EnhancedInput",
				"GameplayTags",
				"AudioMixer",
				"Projects",

				// Shared editor feature infrastructure
				"ExtendedFoundationEditor",
				"ToolMenus",
				"Json",
				"DeveloperSettings",
				"PropertyEditor",

				// Localization Workbench
				"AssetRegistry",
				"Localization",
				"LocalizationCommandletExecution",
				"DesktopPlatform",
				"LocalizationService",
				"UMG",
				"InternationalizationSettings",
				"SourceControl",

				// Extended Log window
				"ApplicationCore",
				"UnrealExtendedFrameworkLog",
				"ExtendedFoundation",
				"DirectoryWatcher",
				"MainFrame"
			});
		}
	}
}
