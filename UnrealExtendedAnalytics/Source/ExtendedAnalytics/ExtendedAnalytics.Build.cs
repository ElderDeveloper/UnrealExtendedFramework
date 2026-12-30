// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedAnalytics : ModuleRules
{
    public ExtendedAnalytics(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "ExtendedFoundation" });
    }
}
