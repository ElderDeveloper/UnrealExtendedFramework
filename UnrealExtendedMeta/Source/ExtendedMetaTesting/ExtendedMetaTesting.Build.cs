// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedMetaTesting : ModuleRules
{
    public ExtendedMetaTesting(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation", "ExtendedMeta" });
        PrivateDependencyModuleNames.AddRange(new[] { "ExtendedMetaBlueprints", "GameplayTags" });
    }
}
