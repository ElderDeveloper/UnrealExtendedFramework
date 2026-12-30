// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedSQLGameplayEditor : ModuleRules
{
	public ExtendedSQLGameplayEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		bEnableExceptions = true; // the script of the page throws, and it catches everything that it throws
		FPSemantics = FPSemanticsMode.Precise; // its numbers follow JavaScript, NaN included
		CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Off; // its blocks reuse names
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject" });
		PrivateDependencyModuleNames.AddRange(new[] {
			"Engine", "SQLiteCore", "Projects", "ApplicationCore", "Slate", "SlateCore", "InputCore", "UnrealEd",
			"ExtendedFoundationEditor", "ExtendedSQLEditor", "ToolMenus", "ContentBrowser", "AssetRegistry", "DesktopPlatform", "ImageCore", "Json", "RenderCore", "RHI", "UMG", "SourceControl"
		});
		AddEngineThirdPartyPrivateStaticDependencies(Target, "zlib", "UElibPNG", "FreeType2", "ICU", "HarfBuzz");
	}
}
