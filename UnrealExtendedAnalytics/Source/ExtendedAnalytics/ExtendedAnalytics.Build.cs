// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedAnalytics : ModuleRules
{
    public ExtendedAnalytics(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "GameplayTags", "ExtendedFoundation" });
        if (Target.bBuildEditor)
        {
            // Offline provider coexistence test only. No Unreal provider dependency in games.
            PrivateDependencyModuleNames.Add("Analytics");
            DynamicallyLoadedModuleNames.Add("AnalyticsLog");
        }
    }
}
