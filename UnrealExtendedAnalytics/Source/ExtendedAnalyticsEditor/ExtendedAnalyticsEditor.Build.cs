// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedAnalyticsEditor : ModuleRules
{
    public ExtendedAnalyticsEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "ApplicationCore", "BlueprintGraph", "DesktopPlatform",
            "InputCore", "Json", "Projects", "Settings", "SettingsEditor", "SQLiteCore", "Slate", "SlateCore", "ToolMenus", "UnrealEd",
            "ExtendedFoundation", "ExtendedFoundationEditor", "ExtendedAnalytics"
        });
    }
}
