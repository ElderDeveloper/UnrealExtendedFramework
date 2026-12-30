// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class ExtendedSQLEditor : ModuleRules
{
	public ExtendedSQLEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
#if UE_5_9_OR_LATER
		// Let UBT select the bundled interpreter, including engines with versioned Python folders.
		ExternalDependencies.Add(EnginePythonLocation.DataFile.FullName);
		var Python = EnginePythonLocation.GetHostInterpreter();
		if (Python != null)
		{
			string RelativePath = Path.GetRelativePath(EngineDirectory, Python.FullName).Replace('\\', '/');
			PrivateDefinitions.Add($"ESQL_ENGINE_PYTHON=\"{RelativePath}\"");
		}
#else
		PrivateDefinitions.Add("ESQL_ENGINE_PYTHON=\"Binaries/ThirdParty/Python3/Win64/python.exe\"");
#endif
		if (Target.Platform == UnrealTargetPlatform.Win64) PublicSystemLibraries.Add("bcrypt.lib");
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Json", "ExtendedSQL", "ExtendedSQLNet", "ExtendedFoundation", "DeveloperSettings", "UMG", "Blutility" });
		PrivateDependencyModuleNames.AddRange(new[] {
			"SQLiteCore", "Projects", "ApplicationCore", "Slate", "SlateCore", "UnrealEd", "JsonUtilities",
			"PropertyEditor", "Kismet", "BlueprintGraph", "ExtendedSQLNodes", "GraphEditor", "GameplayTags",
			"ClassViewer", "InputCore", "ToolWidgets", "DeveloperToolSettings",
			"ExtendedFoundationEditor", "ToolMenus", "SourceControl", "ContentBrowser", "AssetRegistry", "DesktopPlatform"
		});
	}
}
