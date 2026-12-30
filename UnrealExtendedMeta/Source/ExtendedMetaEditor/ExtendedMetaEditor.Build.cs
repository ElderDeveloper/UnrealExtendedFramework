// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedMetaEditor : ModuleRules
{
    public ExtendedMetaEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation", "ExtendedMeta" });
        PrivateDependencyModuleNames.AddRange(new[] { "ExtendedFoundationEditor", "ToolMenus", "Slate", "SlateCore", "UnrealEd", "Projects" });
    }
}
